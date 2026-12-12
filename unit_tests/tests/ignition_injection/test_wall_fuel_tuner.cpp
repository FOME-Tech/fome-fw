#include "pch.h"
#include "wall_fuel_tuner.h"

#include <cmath>
#include <complex>
#include <random>
#include <vector>

namespace {
// The model's complex frequency response (fuel -> cylinder fuel) that the fit
// recovers.  With cycleSec > 0 the film is the per-cycle one WallFuel::adjust
// inverts, otherwise its continuous limit.
std::complex<float> synthH(float f, float tau, float taus, float beta, float td, float cycleSec) {
	using cf = std::complex<float>;
	float w = 2 * static_cast<float>(M_PI) * f;
	cf delay = std::polar(1.0f, -w * td);
	cf sensor = cf(1, 0) / cf(1, w * taus);
	cf wall;
	if (cycleSec > 0) {
		float alpha = std::exp(-cycleSec / tau);
		cf zInv = std::polar(1.0f, -w * cycleSec);
		wall = (1 - beta) + beta * (1 - alpha) * zInv / (1.0f - alpha * zInv);
	} else {
		wall = cf(1, (1 - beta) * w * tau) / cf(1, w * tau);
	}
	return delay * sensor * wall;
}

void checkFreqFit(float trueTau, float trueTaus, float trueBeta, float trueTd, float cycleSec) {
	constexpr int n = 9;
	const int harmonics[n] = {1, 2, 3, 5, 8, 13, 21, 34, 55};
	float freq[n];
	float hRe[n], hIm[n];
	for (int k = 0; k < n; k++) {
		freq[k] = harmonics[k] / WallFuelTuner::MS_BASE_PERIOD_S;
		auto H = synthH(freq[k], trueTau, trueTaus, trueBeta, trueTd, cycleSec);
		hRe[k] = H.real();
		hIm[k] = H.imag();
	}

	WallModelFit fit = fitWallModel(freq, hRe, hIm, nullptr, n, cycleSec);

	EXPECT_NEAR(fit.tau, trueTau, 0.03f * trueTau);
	EXPECT_NEAR(fit.beta, trueBeta, 0.02f);
	EXPECT_NEAR(fit.sensorTau, trueTaus, 0.1f * trueTaus);
	EXPECT_NEAR(fit.deadTimeSec, trueTd, 0.005f);
	EXPECT_LT(fit.rmsResidual, 0.005f);
}
} // namespace

// Exact data, parameters off the search grid: the refinement must find them.
TEST(WallFuelTuner, fitFreqExact) {
	checkFreqFit(0.241f, 0.0505f, 0.4f, 0.04f, 0);
	checkFreqFit(0.15f, 0.05f, 0.25f, 0.077f, 0);
	checkFreqFit(0.9f, 0.09f, 0.6f, 0.21f, 0);
}

// The same with the per-cycle film at idle, where a cycle is comparable to tau.
TEST(WallFuelTuner, fitFreqExactPerCycle) {
	checkFreqFit(0.25f, 0.08f, 0.3f, 0.2f, 120 / 800.0f);
	checkFreqFit(0.8f, 0.08f, 0.55f, 0.18f, 120 / 1200.0f);
}

// With the exhaust path known (here two lags and a delay, which the free fit
// can't represent), only tau and beta are fitted.
TEST(WallFuelTuner, fitFilmKnownPath) {
	constexpr int n = 6;
	float freq[n];
	float hRe[n], hIm[n], pRe[n], pIm[n];
	const float tau = 0.25f, beta = 0.3f, cycle = 120 / 900.0f;
	for (int k = 0; k < n; k++) {
		freq[k] = (2 * k + 1) / 3.0f;
		float w = 2 * static_cast<float>(M_PI) * freq[k];
		auto path = 0.97f * std::polar(1.0f, -w * 0.2f) / std::complex<float>(1, w * 0.05f) /
					std::complex<float>(1, w * 0.04f);
		auto H = path * synthH(freq[k], tau, 0, beta, 0, cycle);
		pRe[k] = path.real();
		pIm[k] = path.imag();
		hRe[k] = H.real();
		hIm[k] = H.imag();
	}

	WallModelFit fit = fitWallFilm(freq, hRe, hIm, pRe, pIm, nullptr, n, cycle);
	EXPECT_NEAR(fit.tau, tau, 0.01f * tau);
	EXPECT_NEAR(fit.beta, beta, 0.005f);
	EXPECT_LT(fit.rmsResidual, 1e-3f);
	// 10 grid nodes, then a few Gauss-Newton steps
	EXPECT_LE(fit.evaluations, 20);
}

namespace {
// Noisy measurements of a known film behind a known path: square wave tones
// at 900 rpm, each tone's noise inversely proportional to its excitation (the
// weights the tuner passes are the excitation power).
struct NoisyFilm {
	static constexpr int n = 5;
	static constexpr float cycle = 120 / 900.0f;
	float freq[n], wt[n], pRe[n], pIm[n];
	std::complex<float> h[n];

	NoisyFilm(float tau, float beta) {
		for (int k = 0; k < n; k++) {
			int harmonic = 2 * k + 1;
			freq[k] = harmonic / 3.0f;
			wt[k] = 1.0f / (harmonic * harmonic);
			float w = 2 * static_cast<float>(M_PI) * freq[k];
			auto path = std::polar(1.0f, -w * 0.25f) / std::complex<float>(1, w * 0.05f) /
						std::complex<float>(1, w * 0.03f);
			pRe[k] = path.real();
			pIm[k] = path.imag();
			h[k] = path * synthH(freq[k], tau, 0, beta, 0, cycle);
		}
	}

	WallModelFit fit(std::mt19937& rng, float noise) const {
		std::normal_distribution<float> normal(0, 1);
		float hRe[n], hIm[n];
		for (int k = 0; k < n; k++) {
			float sd = noise * sqrtf(wt[0] / wt[k]);
			hRe[k] = h[k].real() + sd * normal(rng);
			hIm[k] = h[k].imag() + sd * normal(rng);
		}
		return fitWallFilm(freq, hRe, hIm, pRe, pIm, wt, n, cycle);
	}
};
} // namespace

// The reported standard deviations match the actual scatter of tau and beta
// over many noisy measurements.
TEST(WallFuelTuner, fitFilmErrorBars) {
	NoisyFilm film(0.25f, 0.3f);
	std::mt19937 rng(1234);

	constexpr int runs = 400;
	std::vector<float> lnTau, beta;
	float sigmaLnTau = 0, sigmaBeta = 0;
	for (int i = 0; i < runs; i++) {
		WallModelFit fit = film.fit(rng, 0.01f);
		lnTau.push_back(logf(fit.tau));
		beta.push_back(fit.beta);
		sigmaLnTau += fit.tauSigma / fit.tau / runs;
		sigmaBeta += fit.betaSigma / runs;
	}

	auto stddev = [](const std::vector<float>& v) {
		float mean = 0, var = 0;
		for (float x : v) {
			mean += x / v.size();
		}
		for (float x : v) {
			var += (x - mean) * (x - mean) / (v.size() - 1);
		}
		return sqrtf(var);
	};

	// The residual-based variance has only 2 * 5 - 2 degrees of freedom, so
	// each run's sigma is rough, but on average it's right.
	EXPECT_NEAR(sigmaLnTau / stddev(lnTau), 1, 0.25f);
	EXPECT_NEAR(sigmaBeta / stddev(beta), 1, 0.25f);
}

// With no film there's no tau to find; the fit has to say so.
TEST(WallFuelTuner, fitFilmNoFilm) {
	NoisyFilm film(0.25f, 0);
	std::mt19937 rng(99);

	WallModelFit fit = film.fit(rng, 0.005f);
	EXPECT_LT(fit.beta, 0.03f);
	EXPECT_FALSE(fit.tauSigma <= 0.25f * fit.tau) << fit.tauSigma;
}

// ---------------------------------------------------------------------------
// End-to-end: run the real WallFuelTuner module and the real fuel path
// (getRunningFuel, WallFuel::adjust, WallFuelController) against a simulated
// engine.  The engine's fuel film behaves exactly like the model FOME's
// correction inverts; everything between the film and the lambda reading is
// deliberately not what the tuner assumes: per-cylinder injection, spark and
// exhaust timing, sensors that see only some cylinders, two-lag sensors with
// different rich and lean slopes, an injector offset, and a misfire that reads
// lean by an amount the tuner doesn't know.  The identified tau and beta are then
// put into the real correction, which must cancel most of the film's error on a
// fuel demand step.

#include "fuel_math.h"

#include <deque>

namespace {
constexpr int cylinderCount = 4;
constexpr int maxSensors = 2;
constexpr float airPerCylGrams = 0.15f;
constexpr float stoich = 14.7f;
constexpr float simStepSec = 0.001f;

// firing order 1-3-4-2: where each cylinder's spark falls in the cycle
constexpr float sparkPhase[cylinderCount] = {0, 0.75f, 0.25f, 0.5f};
// injection this far (in cycles) before the spark it fills: closed valve, during the exhaust stroke
constexpr float injectionLead = 0.6f;
// spark to the charge leaving through the exhaust valve, in cycles
constexpr float exhaustLag = 0.3f;

struct PlantConfig {
	const char* name;
	float rpm;
	float tau; // true film
	float beta;
	int sensorCount;
	float feed[maxSensors][cylinderCount];		   // how much of each cylinder's exhaust each sensor sees
	float transportSec[maxSensors][cylinderCount]; // exhaust valve to sensor
	float lag1, lag2;							   // the sensor is two first-order lags
	float richSlope, leanSlope;					   // reading = 1 + (lambda - 1) * slope
	float injectorOffset;						   // every injection delivers this fraction of base fuel extra
	float misfireLean;							   // a misfire reads lambda * (1 + this)
	float noise;								   // peak sensor noise, lambda
	uint8_t bank[cylinderCount];				   // cylinderBankSelect
	// After a cut, every cylinder runs rich by up to this fraction for about a
	// second, as when the airmass estimate follows the rpm dip faster than the
	// manifold does.
	float richTail;
	float rpmSwing;	  // the rpm reading swings +/- this much (the plant doesn't)
	bool deadLambda3; // lambda 3 is configured, but never reads
};

class FilmEngineSim {
public:
	explicit FilmEngineSim(const PlantConfig& pc)
		: m_pc(pc) {
		float cycle = 120 / pc.rpm;
		float a = alpha();
		for (int c = 0; c < cylinderCount; c++) {
			m_nextSpark[c] = cycle * (1 + sparkPhase[c]);
			m_nextInjection[c] = m_nextSpark[c] - injectionLead * cycle;
			float injected = baseFuel() * (1 + pc.injectorOffset);
			m_film[c] = pc.beta / (1 - a) * injected;
			m_charge[c] = injected;
		}
		float lambda0 = 1 / (1 + pc.injectorOffset);
		for (int s = 0; s < maxSensors; s++) {
			for (int c = 0; c < cylinderCount; c++) {
				m_hold[s][c] = lambda0;
			}
			m_lag1[s] = lambda0;
			m_lag2[s] = lambda0;
		}
	}

	float baseFuel() const {
		return airPerCylGrams / stoich;
	}

	// Per-cycle fraction of the film that stays on the wall, the same expression
	// the correction uses (WallFuelController::onFastCallback).
	float alpha() const {
		return expf(-120 / (m_pc.rpm * m_pc.tau));
	}

	// Run the engine for `seconds`.  desiredMult scales the fuel requested before
	// the correction, to make fuel demand steps.
	void run(float seconds, float desiredMult = 1) {
		auto& tuner = engine->module<WallFuelTuner>().unmock();
		auto& wallController = engine->module<WallFuelController>().unmock();
		float cycle = 120 / m_pc.rpm;

		int steps = (int)(seconds / simStepSec + 0.5f);
		for (int i = 0; i < steps; i++) {
			m_t += simStepSec;
			advanceTimeUs((int)(1e6f * simStepSec + 0.5f));
			m_ms++;

			for (int c = 0; c < cylinderCount; c++) {
				if (m_t >= m_nextInjection[c]) {
					inject(c, desiredMult);
					m_nextInjection[c] += cycle;
				}
				if (m_t >= m_nextSpark[c]) {
					spark(c);
					m_nextSpark[c] += cycle;
				}
			}

			for (int s = 0; s < m_pc.sensorCount; s++) {
				updateSensor(s);
			}

			if (m_ms % 4 == 0) {
				if (m_pc.rpmSwing > 0) {
					Sensor::setMockValue(SensorType::Rpm, m_pc.rpm + m_pc.rpmSwing * sinf(2 * CONST_PI * 0.5f * m_t));
				}
				for (int s = 0; s < m_pc.sensorCount; s++) {
					float n = m_pc.noise * (2 * rand01() - 1);
					float y = m_lag2[s];
					float slope = y < 1 ? m_pc.richSlope : m_pc.leanSlope;
					Sensor::setMockValue(s == 0 ? SensorType::Lambda1 : SensorType::Lambda2, 1 + (y - 1) * slope + n);
				}
				tuner.onFastCallback();
				wallController.onFastCallback();
			}
			if (m_ms % 50 == 0) {
				tuner.onSlowCallback();
			}
		}
	}

	// Integrated |delivered - desired| fuel since the last reset, relative to the
	// desired fuel (the injector offset is a constant and is left out).
	float fuelError() const {
		return m_fuelErr;
	}

	void resetFuelError() {
		m_fuelErr = 0;
	}

private:
	void inject(int c, float desiredMult) {
		engine->module<WallFuelTuner>()->onInjection(c);

		float desired = getRunningFuel(baseFuel() * desiredMult);
		float cmd = m_wallFuel[c].adjust(desired);
		float offset = m_pc.injectorOffset * baseFuel();
		float injected = cmd + offset;

		// the true film: per cycle a fraction beta of the injected fuel lands on
		// the wall and a fraction (1 - alpha) of the film leaves it
		float a = alpha();
		float delivered = (1 - m_pc.beta) * injected + (1 - a) * m_film[c];
		m_film[c] = a * m_film[c] + m_pc.beta * injected;
		m_charge[c] = delivered;

		m_fuelErr += fabsf(delivered - offset - desired) / desired;
	}

	void spark(int c) {
		bool cut = engine->module<WallFuelTuner>()->shouldSkipSpark(c);
		float lambda = airPerCylGrams / (m_charge[c] * stoich);
		float sinceCut = m_t - m_lastCut;
		lambda *= 1 - m_pc.richTail * (1 - expf(-sinceCut / 0.2f)) * expf(-sinceCut / 1.0f);
		if (cut) {
			lambda *= 1 + m_pc.misfireLean;
			m_lastCut = m_t;
		}
		float exhaust = m_t + exhaustLag * 120 / m_pc.rpm;
		for (int s = 0; s < m_pc.sensorCount; s++) {
			if (m_pc.feed[s][c] > 0) {
				m_exhaust[s].push_back({exhaust + m_pc.transportSec[s][c], c, lambda});
			}
		}
	}

	void updateSensor(int s) {
		// Each cylinder's exhaust reaching the sensor holds until its next slug
		// arrives; the sensor sees their mix.  Arrivals may come out of order
		// when cylinders have different transport delays, so scan them all.
		auto& q = m_exhaust[s];
		for (auto it = q.begin(); it != q.end();) {
			if (it->time <= m_t) {
				m_hold[s][it->cylinder] = it->lambda;
				it = q.erase(it);
			} else {
				++it;
			}
		}

		float sum = 0, wsum = 0;
		for (int c = 0; c < cylinderCount; c++) {
			sum += m_pc.feed[s][c] * m_hold[s][c];
			wsum += m_pc.feed[s][c];
		}
		float x = sum / wsum;
		m_lag1[s] += (x - m_lag1[s]) * (1 - expf(-simStepSec / m_pc.lag1));
		m_lag2[s] += (m_lag1[s] - m_lag2[s]) * (1 - expf(-simStepSec / m_pc.lag2));
	}

	float rand01() {
		m_seed = m_seed * 1664525u + 1013904223u;
		return ((m_seed >> 8) & 0xFFFF) / 65535.0f;
	}

	struct Slug {
		float time;
		int cylinder;
		float lambda;
	};

	const PlantConfig m_pc;
	float m_t = 0;
	int m_ms = 0;
	float m_nextInjection[cylinderCount];
	float m_nextSpark[cylinderCount];
	float m_film[cylinderCount];
	float m_charge[cylinderCount];
	WallFuel m_wallFuel[cylinderCount];
	std::deque<Slug> m_exhaust[maxSensors];
	float m_hold[maxSensors][cylinderCount];
	float m_lag1[maxSensors];
	float m_lag2[maxSensors];
	float m_fuelErr = 0;
	float m_lastCut = -1e6f;
	uint32_t m_seed = 12345;
};

void setUpEngine(const PlantConfig& pc) {
	// neutral fuel corrections, so commanded fuel is base fuel times the tuner's perturbation
	engine->fuelComputer.running.intakeTemperatureCoefficient = 1;
	engine->fuelComputer.running.coolantTemperatureCoefficient = 1;
	engine->fuelComputer.running.postCrankingFuelCorrection = 1;
	engine->engineState.baroCorrection = 1;
	engine->engineState.cylinderCount = cylinderCount;

	// the correction starts on, with deliberately wrong values: the tuner must turn it off
	engineConfiguration->complexWallModel = false;
	engineConfiguration->wwaeTau = 0.05f;
	engineConfiguration->wwaeBeta = 0.05f;

	for (int c = 0; c < cylinderCount; c++) {
		engineConfiguration->cylinderBankSelect[c] = pc.bank[c];
	}

	Sensor::setMockValue(SensorType::Rpm, pc.rpm);
	for (int s = 0; s < pc.sensorCount; s++) {
		Sensor::setMockValue(s == 0 ? SensorType::Lambda1 : SensorType::Lambda2, 1);
	}
	if (pc.deadLambda3) {
		Sensor::setInvalidMockValue(SensorType::Lambda3);
	}
}

// Fuel error of a 15 % fuel demand step at constant air with the correction set
// to (tau, beta), relative to the same step uncorrected.
float residualFilmError(FilmEngineSim& sim, float trueTau, float tau, float beta) {
	auto stepError = [&](float t, float b) {
		engineConfiguration->wwaeTau = t;
		engineConfiguration->wwaeBeta = b;
		// The correction's film starts empty when it's enabled (it doesn't track
		// the film while disabled), so let it fill before measuring.
		sim.run(3 + 6 * trueTau);
		sim.resetFuelError();
		sim.run(3, 1.15f);
		sim.run(3, 1.0f);
		return sim.fuelError();
	};

	float uncorrected = stepError(0, 0);
	return stepError(tau, beta) / uncorrected;
}

struct E2eResult {
	bool ok;
	WallFuelTuner::SensorResult sensor[maxSensors];
	float residualFilmError[maxSensors];
	float response[cylinderCount][maxSensors];
	uint32_t badLambda;
	bool lambda3Valid;
};

E2eResult
identifyAndCheck(const PlantConfig& pc, bool multisine = false, const WallFuelTuner::CylinderMap* map = nullptr) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setUpEngine(pc);

	FilmEngineSim sim(pc);
	sim.run(2);

	auto& tuner = engine->module<WallFuelTuner>().unmock();
	tuner.setFixedMap(map);
	if (multisine) {
		tuner.startMultisine(0.06f, 4);
	} else {
		tuner.start(0.06f, 1500, 10);
	}

	for (int i = 0; i < 4000 && !tuner.hasResult() && tuner.isActive(); i++) {
		sim.run(0.1f);
	}
	sim.run(0.2f);

	E2eResult r{};
	r.ok = tuner.hasResult();
	r.badLambda = tuner.getBadLambdaCount();
	r.lambda3Valid = tuner.getResult(2).valid;
	if (!r.ok) {
		return r;
	}

	for (int c = 0; c < cylinderCount; c++) {
		for (int s = 0; s < pc.sensorCount; s++) {
			r.response[c][s] = tuner.getCutResponse(c, s);
		}
	}

	for (int s = 0; s < pc.sensorCount; s++) {
		r.sensor[s] = tuner.getResult(s);
		if (!r.sensor[s].valid) {
			continue;
		}
		r.residualFilmError[s] = residualFilmError(sim, pc.tau, r.sensor[s].fit.tau, r.sensor[s].fit.beta);

		const auto& sr = r.sensor[s];
		printf("wwtune e2e %-14s %s lambda %d: true tau %.3f beta %.2f | fit tau %.3f +/- %.3f beta %.3f +/- %.3f "
			   "gain %.3f | RMS %.4f | path %.0f ms, tail %+.0f%% | problems %d | %d evaluations | residual film "
			   "error %.0f%%\n",
			   pc.name,
			   multisine ? "ms " : "sq ",
			   s + 1,
			   pc.tau,
			   pc.beta,
			   sr.fit.tau,
			   sr.fit.tauSigma,
			   sr.fit.beta,
			   sr.fit.betaSigma,
			   sr.gain,
			   sr.fit.rmsResidual,
			   1000 * sr.pathDelay,
			   100 * sr.tailRatio,
			   sr.problems,
			   sr.fit.evaluations,
			   100 * r.residualFilmError[s]);
	}

	return r;
}

void expectRecovered(const PlantConfig& pc, const E2eResult& r) {
	ASSERT_TRUE(r.ok) << pc.name;
	for (int s = 0; s < pc.sensorCount; s++) {
		const auto& sr = r.sensor[s];
		ASSERT_TRUE(sr.valid) << pc.name << " sensor " << s;
		EXPECT_TRUE(sr.usable()) << pc.name << " sensor " << s << " problems " << (int)sr.problems;
		EXPECT_NEAR(sr.fit.tau, pc.tau, 0.1f * pc.tau) << pc.name << " sensor " << s;
		EXPECT_NEAR(sr.fit.beta, pc.beta, 0.04f) << pc.name << " sensor " << s;
		// the fitted correction must remove most of the film's fuel error
		EXPECT_LT(r.residualFilmError[s], 0.15f) << pc.name << " sensor " << s;
	}
}

// One sensor after the collector, seeing every cylinder equally, a single lag.
const PlantConfig shared{
		"shared sensor",
		900,
		0.25f,
		0.30f,
		1,
		{{1, 1, 1, 1}},
		{{0.15f, 0.15f, 0.15f, 0.15f}},
		0.08f,
		0.001f,
		1,
		1,
		0,
		0.5f,
		0.004f,
		{0, 0, 0, 0},
		0,
		0,
		false};

// Everything the tuner doesn't model: a two-lag sensor with different rich and
// lean slopes, cylinders reaching it with different delays, an injector that
// delivers 2 % extra on every pulse, and a big misfire spike.
const PlantConfig realistic{
		"realistic",
		900,
		0.25f,
		0.30f,
		1,
		{{1, 1, 1, 1}},
		{{0.12f, 0.15f, 0.17f, 0.14f}},
		0.05f,
		0.04f,
		0.95f,
		1.03f,
		0.02f,
		0.8f,
		0.004f,
		{0, 0, 0, 0},
		0,
		0,
		false};

// Like the MR2: one sensor in the runner of cylinder 2 and one in cylinder 4,
// each with a little reversion from a neighbour.
const PlantConfig twoRunnerSensors{
		"runner sensors",
		900,
		0.25f,
		0.30f,
		2,
		{{0.1f, 1, 0, 0}, {0, 0, 0.1f, 1}},
		{{0.08f, 0.05f, 0, 0}, {0, 0, 0.08f, 0.05f}},
		0.05f,
		0.03f,
		1,
		1,
		0,
		0.5f,
		0.004f,
		{0, 0, 1, 1},
		0,
		0,
		false};

// The MR2 as it is: lambda 1 in cylinder 2's runner, lambda 2 in cylinder 3's,
// which aren't neighbours in the firing order.
const PlantConfig mr2{
		"mr2",
		1000,
		0.25f,
		0.30f,
		2,
		{{0, 1, 0, 0}, {0, 0, 1, 0}},
		{{0, 0.06f, 0, 0}, {0, 0, 0.06f, 0}},
		0.05f,
		0.03f,
		1,
		1,
		0,
		0.5f,
		0.004f,
		{0, 0, 1, 1},
		0,
		0,
		false};

// The map the console command sets for the MR2.
const WallFuelTuner::CylinderMap mr2Map = {
		{1 << 1, 1 << 2, 0, 0},
		{1 << 1, 1 << 2, 0, 0},
};
} // namespace

// Sanity check of the harness itself: the true parameters cancel the film.
TEST(WallFuelTunerE2e, truthCancelsFilm) {
	for (const auto* pc : {&shared, &realistic}) {
		EngineTestHelper eth(engine_type_e::TEST_ENGINE);
		setUpEngine(*pc);
		FilmEngineSim sim(*pc);
		EXPECT_LT(residualFilmError(sim, pc->tau, pc->tau, pc->beta), 0.01f) << pc->name;
	}
}

TEST(WallFuelTunerE2e, sharedSensor) {
	auto r = identifyAndCheck(shared);
	expectRecovered(shared, r);
	EXPECT_NEAR(r.sensor[0].gain, 1, 0.02f);
	EXPECT_EQ(r.sensor[0].feedMask, 0b1111);
}

TEST(WallFuelTunerE2e, sharedSensorMultisine) {
	expectRecovered(shared, identifyAndCheck(shared, true));
}

TEST(WallFuelTunerE2e, realisticSensor) {
	auto r = identifyAndCheck(realistic);
	expectRecovered(realistic, r);
	// 2 % extra fuel on every pulse, and the sensor's slopes average ~1
	EXPECT_NEAR(r.sensor[0].gain, 1 / 1.02f, 0.03f);
}

TEST(WallFuelTunerE2e, runnerSensors) {
	auto r = identifyAndCheck(twoRunnerSensors);
	expectRecovered(twoRunnerSensors, r);

	// each sensor is mapped to its own cylinder, with the reversion from its
	// neighbour included in its path
	EXPECT_EQ(r.sensor[0].mainMask, 1 << 1);
	EXPECT_EQ(r.sensor[1].mainMask, 1 << 3);
	EXPECT_EQ(r.sensor[0].feedMask, (1 << 1) | (1 << 0));
	EXPECT_EQ(r.sensor[1].feedMask, (1 << 3) | (1 << 2));
	EXPECT_NEAR(r.response[1][0], 1, 1e-3f);
	EXPECT_NEAR(r.response[0][0], 0.1f, 0.03f);
	EXPECT_NEAR(r.response[3][1], 1, 1e-3f);
	EXPECT_LT(r.response[0][1], WallFuelTuner::CONTRIB_THRESHOLD);
}
TEST(WallFuelTunerE2e, runnerSensorsMultisine) {
	expectRecovered(twoRunnerSensors, identifyAndCheck(twoRunnerSensors, true));
}

// A cut also makes the whole engine run rich for a second afterwards, as on the
// MR2 (the airmass estimate follows the rpm dip faster than the manifold fills).
// The path must come from the lean spike alone: with the tail in it, the area
// half cancels and the centroid moves far earlier.  And since the tail starts
// under the spike, the result must say it isn't usable.
TEST(WallFuelTunerE2e, richTailAfterCuts) {
	auto clean = identifyAndCheck(shared);
	ASSERT_TRUE(clean.ok);

	PlantConfig pc = shared;
	pc.name = "rich tail";
	pc.richTail = 0.05f;
	auto r = identifyAndCheck(pc);
	ASSERT_TRUE(r.ok);
	ASSERT_TRUE(r.sensor[0].valid);

	// The spike alone puts the path ~30 ms early (the tail already pulls down its
	// end); the whole window would put it ~250 ms early.
	EXPECT_NEAR(r.sensor[0].pathDelay, clean.sensor[0].pathDelay, 0.04f);

	// Even so, beta comes out ~0.1 high, so a tail this size isn't usable.
	EXPECT_LT(r.sensor[0].tailRatio, -WallFuelTuner::MAX_TAIL_RATIO);
	EXPECT_TRUE(r.sensor[0].problems & WallFuelTuner::PROBLEM_RICH_TAIL);
	EXPECT_FALSE(r.sensor[0].usable());

	EXPECT_NEAR(clean.sensor[0].tailRatio, 0, 0.01f);
}

// The rpm moving during the test: the fit may look fine, but tau and beta aren't
// usable.
TEST(WallFuelTunerE2e, rpmMovedNotUsable) {
	PlantConfig pc = shared;
	pc.name = "rpm moved";
	pc.rpmSwing = 200;
	auto r = identifyAndCheck(pc);
	ASSERT_TRUE(r.ok);
	ASSERT_TRUE(r.sensor[0].valid);
	EXPECT_EQ(r.sensor[0].problems, WallFuelTuner::PROBLEM_RPM_MOVED);
	EXPECT_FALSE(r.sensor[0].usable());
}

// A lambda input that's configured, with no sensor or controller behind it: not
// used, and not counted as bad samples.
TEST(WallFuelTunerE2e, deadLambdaInputIgnored) {
	PlantConfig pc = shared;
	pc.name = "dead lambda 3";
	pc.deadLambda3 = true;
	auto r = identifyAndCheck(pc);
	expectRecovered(pc, r);
	EXPECT_EQ(r.badLambda, 0u);
	EXPECT_FALSE(r.lambda3Valid);
}

// The cylinder map given rather than measured: no mapping cuts, and the shape
// cuts on just the mapped cylinders.
TEST(WallFuelTunerE2e, fixedMap) {
	auto r = identifyAndCheck(mr2, false, &mr2Map);
	expectRecovered(mr2, r);
	EXPECT_EQ(r.sensor[0].feedMask, 1 << 1);
	EXPECT_EQ(r.sensor[1].feedMask, 1 << 2);
	// each sensor sees the other's cuts, which show no tail here
	EXPECT_GT(r.sensor[0].tailCuts, WallFuelTuner::MIN_TAIL_CUTS);
	EXPECT_NEAR(r.sensor[0].tailRemoved, 0, 0.05f);
}

// The rich tail after every cut, with each sensor seeing cuts on a cylinder it
// doesn't: the tail measured there is subtracted, and tau and beta come out
// right and usable, where the shared sensor's (richTailAfterCuts) can't.
TEST(WallFuelTunerE2e, richTailSubtracted) {
	PlantConfig pc = mr2;
	pc.name = "mr2 rich tail";
	pc.richTail = 0.05f;
	auto r = identifyAndCheck(pc, false, &mr2Map);
	expectRecovered(pc, r);
	for (int s = 0; s < 2; s++) {
		// big enough to be refused without the subtraction
		EXPECT_LT(r.sensor[s].tailRemoved, -2 * WallFuelTuner::MAX_TAIL_RATIO) << s;
		EXPECT_GT(r.sensor[s].tailRatio, -WallFuelTuner::MAX_TAIL_RATIO) << s;
	}
}
