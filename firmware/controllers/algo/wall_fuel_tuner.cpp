/*
 * @file wall_fuel_tuner.cpp
 *
 * @author Matthew Kennedy
 *
 * See wall_fuel_tuner.h for theory of operation.
 */

#include "pch.h"
#include "wall_fuel_tuner.h"

#include <cmath>
#include <complex>

using cf = std::complex<float>;

namespace {
// Coarse grid for the parameter search; the best node is then refined.
constexpr float TAU_MIN = 0.02f;
constexpr float TAU_MAX = 4.0f;
constexpr int TAU_STEPS = 24;

constexpr float TAUS_MIN = 0.01f;
constexpr float TAUS_MAX = 0.5f;
constexpr int TAUS_STEPS = 14;

constexpr float TD_MAX_S = 0.5f;
constexpr int TD_STEPS = 26;

constexpr SensorType lambdaSensors[WallFuelTuner::MAX_SENSORS] = {
		SensorType::Lambda1,
		SensorType::Lambda2,
		SensorType::Lambda3,
		SensorType::Lambda4,
};

// Append text to a buffer, truncating to fit.
void appendText(char*& p, char* end, const char* text) {
	while (*text && end - p > 1) {
		*p++ = *text++;
	}
	*p = 0;
}

// Append v with the given decimals to a text buffer, "-" for NaN.  Avoids
// pulling a full printf into the firmware for progress lines.
void appendFixed(char*& p, char* end, float v, int decimals) {
	if (end - p < 16) {
		return;
	}
	*p++ = ' ';
	if (std::isnan(v)) {
		*p++ = '-';
		*p = 0;
		return;
	}
	int scale = 1;
	for (int i = 0; i < decimals; i++) {
		scale *= 10;
	}
	long n = lroundf(std::min(std::abs(v), 1e6f) * scale);
	if (v < 0 && n > 0) {
		*p++ = '-';
	}
	long whole = n / scale;
	char digits[12];
	int nd = 0;
	do {
		digits[nd++] = '0' + whole % 10;
		whole /= 10;
	} while (whole > 0);
	while (nd > 0) {
		*p++ = digits[--nd];
	}
	if (decimals > 0) {
		*p++ = '.';
		long frac = n % scale;
		for (int i = decimals - 1; i >= 0; i--) {
			long div = 1;
			for (int j = 0; j < i; j++) {
				div *= 10;
			}
			*p++ = '0' + (frac / div) % 10;
		}
	}
	*p = 0;
}

// The film's path from a deposit back into the cylinder, per cycle (see evalModel).
cf filmReturn(float w, float tau, float cycleSec) {
	if (cycleSec > 0) {
		float alpha = expf(-cycleSec / tau);
		cf zInv = std::polar(1.0f, -w * cycleSec);
		return (1 - alpha) * zInv / (1.0f - alpha * zInv);
	}
	return 1.0f / cf(1, w * tau);
}

float logSpaced(float lo, float hi, int i, int n) {
	return lo * expf((float)i / (n - 1) * logf(hi / lo));
}

struct FreqData {
	const float* w; // rad/s
	const float* hRe;
	const float* hIm;
	const float* weight;
	int n;
	float cycleSec; // one engine cycle (each cylinder's film updates once per cycle), 0 for continuous
	const cf* path; // known exhaust + sensor path, or null to model it as delay + lag
};

// Model H = P * F, with P the exhaust and sensor path and F the film:
//   F = 1 + beta * (W - 1),  so  H = P + beta * Q  with  Q = P * (W - 1)
// W is the film's path from a deposit back into the cylinder.  The film updates
// once per cycle Tc (WallFuel::adjust), so with z = e^{jw Tc} and
// alpha = e^{-Tc/tau}:
//   W = (1 - alpha) z^-1 / (1 - alpha z^-1)
// which tends to the continuous 1 / (1 + jw tau) as Tc -> 0.  P is either known
// (d.path) or modelled as e^{-jw Td} / (1 + jw taus).
// Returns the weighted squared error with beta solved in closed form (and clamped).
float evalModel(const FreqData& d, float tau, float taus, float td, float* betaOut) {
	cf P[WallFuelTuner::MAX_TONES];
	cf Q[WallFuelTuner::MAX_TONES];

	float sQQ = 0, sQd = 0;
	for (int j = 0; j < d.n; j++) {
		float w = d.w[j];
		P[j] = d.path ? d.path[j] : std::polar(1.0f, -w * td) / cf(1, w * taus);

		Q[j] = P[j] * (filmReturn(w, tau, d.cycleSec) - 1.0f);

		cf dev = cf(d.hRe[j], d.hIm[j]) - P[j];
		sQQ += d.weight[j] * std::norm(Q[j]);
		sQd += d.weight[j] * std::real(std::conj(Q[j]) * dev);
	}

	float beta = sQQ > 1e-12f ? sQd / sQQ : 0;
	beta = std::clamp(beta, 0.0f, 0.95f);

	float sse = 0;
	for (int j = 0; j < d.n; j++) {
		cf res = cf(d.hRe[j], d.hIm[j]) - P[j] - beta * Q[j];
		sse += d.weight[j] * std::norm(res);
	}

	*betaOut = beta;
	return sse;
}

// Normalize the tone weights and angular frequencies.  False if there's nothing to fit.
bool prepare(const float* freqHz, const float* weight, int nFreq, float* w, float* wt) {
	float wtSum = 0;
	for (int j = 0; j < nFreq; j++) {
		w[j] = 2 * CONST_PI * freqHz[j];
		wt[j] = weight ? weight[j] : 1;
		wtSum += wt[j];
	}
	if (wtSum <= 0 || nFreq < 2) {
		return false;
	}
	for (int j = 0; j < nFreq; j++) {
		wt[j] /= wtSum;
	}
	return true;
}

// Pattern search: try each parameter up and down by its step, keep any
// improvement, halve the steps when nothing improves.
template <int N, typename TCost>
float patternSearch(float* best, float* step, float bestCost, const float* minStep, TCost cost) {
	for (int iter = 0; iter < 400; iter++) {
		bool done = true;
		for (int k = 0; k < N; k++) {
			done &= step[k] <= minStep[k];
		}
		if (done) {
			break;
		}

		bool improved = false;
		for (int k = 0; k < N; k++) {
			for (int sign = -1; sign <= 1; sign += 2) {
				float trial[N];
				for (int i = 0; i < N; i++) {
					trial[i] = best[i];
				}
				trial[k] += sign * step[k];
				float c = cost(trial);
				if (c < bestCost) {
					bestCost = c;
					best[k] = trial[k];
					improved = true;
				}
			}
		}
		if (!improved) {
			for (int k = 0; k < N; k++) {
				step[k] *= 0.5f;
			}
		}
	}
	return bestCost;
}
} // namespace

WallModelFit fitWallModel(
		const float* freqHz, const float* hReal, const float* hImag, const float* weight, int nFreq, float cycleSec) {
	nFreq = std::min(nFreq, (int)WallFuelTuner::MAX_TONES);

	float w[WallFuelTuner::MAX_TONES];
	float wt[WallFuelTuner::MAX_TONES];
	if (!prepare(freqHz, weight, nFreq, w, wt)) {
		return {};
	}

	FreqData d{w, hReal, hImag, wt, nFreq, cycleSec, nullptr};

	// Coarse grid over (tau, taus, Td).  Phase wraps make Td multi-modal, so the
	// grid has to find the right basin before the local refinement.
	float best[3] = {};
	float bestSse = 1e30f;
	for (int di = 0; di < TD_STEPS; di++) {
		float td = TD_MAX_S * di / (TD_STEPS - 1);
		for (int si = 0; si < TAUS_STEPS; si++) {
			float taus = logSpaced(TAUS_MIN, TAUS_MAX, si, TAUS_STEPS);
			for (int ti = 0; ti < TAU_STEPS; ti++) {
				float tau = logSpaced(TAU_MIN, TAU_MAX, ti, TAU_STEPS);
				float beta;
				float sse = evalModel(d, tau, taus, td, &beta);
				if (sse < bestSse) {
					bestSse = sse;
					best[0] = logf(tau);
					best[1] = logf(taus);
					best[2] = td;
				}
			}
		}
	}

	float step[3] = {
			0.5f * logf(TAU_MAX / TAU_MIN) / (TAU_STEPS - 1),
			0.5f * logf(TAUS_MAX / TAUS_MIN) / (TAUS_STEPS - 1),
			0.5f * TD_MAX_S / (TD_STEPS - 1)};
	const float minStep[3] = {1e-3f, 1e-3f, 1e-4f};
	bestSse = patternSearch<3>(best, step, bestSse, minStep, [&](const float* p) {
		float beta;
		return evalModel(d, expf(p[0]), expf(p[1]), std::max(p[2], 0.0f), &beta);
	});

	WallModelFit result;
	result.tau = expf(best[0]);
	result.sensorTau = expf(best[1]);
	result.deadTimeSec = std::max(best[2], 0.0f);
	evalModel(d, result.tau, result.sensorTau, result.deadTimeSec, &result.beta);
	result.rmsResidual = sqrtf(bestSse);
	return result;
}

namespace {
// The film fit with the path known.  The parameters are u = ln(tau), so steps
// and the uncertainty are relative, and beta, which enters linearly:
//   r = H - P - beta * P * (W - 1)
// W and its derivative are cheap once each tone's e^{-jw Tc} is known: per
// cycle, with alpha = e^{-Tc/tau},
//   W = (1 - alpha) z / (1 - alpha z),  dW/dalpha = z (z - 1) / (1 - alpha z)^2,
//   dalpha/du = alpha Tc / tau
// and continuously W = 1 / (1 + jw tau),  dW/du = -jw tau / (1 + jw tau)^2.
struct FilmProblem {
	int n;
	float cycleSec;
	float wt[WallFuelTuner::MAX_TONES];
	float w[WallFuelTuner::MAX_TONES];
	cf h[WallFuelTuner::MAX_TONES];
	cf p[WallFuelTuner::MAX_TONES];
	cf z[WallFuelTuner::MAX_TONES]; // e^{-jw Tc}
	int evaluations = 0;

	static constexpr float BETA_MAX = 0.95f;

	// Weighted cost at (u, beta), with the normal matrix A = J'J and gradient
	// g = J'r of the residuals.
	struct Eval {
		float cost;
		float a[2][2]; // [u, beta]
		float g[2];
	};

	void film(int j, float tau, float alpha, cf& W, cf& dW) const {
		if (cycleSec > 0) {
			cf den = 1.0f - alpha * z[j];
			W = (1 - alpha) * z[j] / den;
			dW = z[j] * (z[j] - 1.0f) / (den * den) * (alpha * cycleSec / tau);
		} else {
			cf den(1, w[j] * tau);
			W = 1.0f / den;
			dW = cf(0, -w[j] * tau) / (den * den);
		}
	}

	float alphaFor(float tau) const {
		return cycleSec > 0 ? expf(-cycleSec / tau) : 0;
	}

	// The least squares beta at u, clamped, and the cost there:
	// |d - beta Q|^2 = |d|^2 - 2 beta Re(Q'd) + beta^2 |Q|^2, with d = H - P.
	float bestBeta(float u, float* costOut) {
		evaluations++;
		float tau = expf(u);
		float alpha = alphaFor(tau);
		float sQQ = 0, sQd = 0, sdd = 0;
		for (int j = 0; j < n; j++) {
			cf W, dW;
			film(j, tau, alpha, W, dW);
			cf Q = p[j] * (W - 1.0f);
			cf d = h[j] - p[j];
			sQQ += wt[j] * std::norm(Q);
			sQd += wt[j] * std::real(std::conj(Q) * d);
			sdd += wt[j] * std::norm(d);
		}
		float beta = sQQ > 1e-12f ? sQd / sQQ : 0;
		beta = std::clamp(beta, 0.0f, BETA_MAX);
		*costOut = std::max(0.0f, sdd - 2 * beta * sQd + beta * beta * sQQ);
		return beta;
	}

	Eval eval(float u, float beta) {
		evaluations++;
		float tau = expf(u);
		float alpha = alphaFor(tau);
		Eval e{};
		for (int j = 0; j < n; j++) {
			cf W, dW;
			film(j, tau, alpha, W, dW);
			cf Q = p[j] * (W - 1.0f);
			cf r = h[j] - p[j] - beta * Q;
			// derivatives of r
			cf J[2] = {-beta * p[j] * dW, -Q};
			e.cost += wt[j] * std::norm(r);
			for (int i = 0; i < 2; i++) {
				e.g[i] += wt[j] * std::real(std::conj(J[i]) * r);
				for (int k = 0; k < 2; k++) {
					e.a[i][k] += wt[j] * std::real(std::conj(J[i]) * J[k]);
				}
			}
		}
		return e;
	}
};
} // namespace

WallModelFit fitWallFilm(
		const float* freqHz,
		const float* hReal,
		const float* hImag,
		const float* pathReal,
		const float* pathImag,
		const float* weight,
		int nFreq,
		float cycleSec) {
	// Fewer grid nodes than the free fit: they only need to land in the right
	// basin, Levenberg-Marquardt does the rest.
	constexpr int GRID = 10;
	constexpr int MAX_ITERATIONS = 30;

	// Static, not on the stack: the tuner fits from the main loop, whose stack is
	// smaller than this.  So this isn't reentrant, which nothing needs.
	static FilmProblem f;
	f.evaluations = 0;
	f.n = std::min(nFreq, (int)WallFuelTuner::MAX_TONES);
	f.cycleSec = cycleSec;
	if (!prepare(freqHz, weight, f.n, f.w, f.wt)) {
		return {};
	}
	for (int j = 0; j < f.n; j++) {
		f.h[j] = cf(hReal[j], hImag[j]);
		f.p[j] = cf(pathReal[j], pathImag[j]);
		f.z[j] = std::polar(1.0f, -f.w[j] * cycleSec);
	}

	const float uMin = logf(TAU_MIN);
	const float uMax = logf(TAU_MAX);

	// Coarse grid in ln(tau), beta solved at each node.
	float u = uMin, beta = 0;
	float bestCost = 1e30f;
	for (int i = 0; i < GRID; i++) {
		float ui = uMin + (uMax - uMin) * i / (GRID - 1);
		float c;
		float bi = f.bestBeta(ui, &c);
		if (c < bestCost) {
			bestCost = c;
			u = ui;
			beta = bi;
		}
	}

	// Levenberg-Marquardt on (u, beta).  Gauss-Newton steps when they reduce the
	// cost, shading towards small gradient steps when they don't.
	auto cur = f.eval(u, beta);
	float lambda = 1e-3f;
	int iterations = 0;
	for (; iterations < MAX_ITERATIONS; iterations++) {
		float a00 = cur.a[0][0] * (1 + lambda);
		float a11 = cur.a[1][1] * (1 + lambda);
		float a01 = cur.a[0][1];
		float det = a00 * a11 - a01 * a01;
		if (!(det > 0)) {
			break;
		}
		float du = -(a11 * cur.g[0] - a01 * cur.g[1]) / det;
		float db = -(a00 * cur.g[1] - a01 * cur.g[0]) / det;

		float uTry = std::clamp(u + du, uMin, uMax);
		float bTry = std::clamp(beta + db, 0.0f, FilmProblem::BETA_MAX);
		if (std::abs(uTry - u) < 1e-5f && std::abs(bTry - beta) < 1e-5f) {
			// converged, or pinned against a bound
			break;
		}

		auto next = f.eval(uTry, bTry);
		if (next.cost < cur.cost) {
			u = uTry;
			beta = bTry;
			cur = next;
			lambda = std::max(lambda * 0.1f, 1e-7f);
		} else {
			// A step this small that doesn't reduce the cost is down in the float
			// rounding of the cost: done.
			bool tiny = std::abs(uTry - u) < 1e-3f && std::abs(bTry - beta) < 1e-3f;
			lambda *= 10;
			if (tiny || lambda > 1e6f) {
				break;
			}
		}
	}

	WallModelFit result{};
	result.tau = expf(u);
	result.beta = beta;
	result.rmsResidual = sqrtf(cur.cost);
	result.evaluations = f.evaluations;
	result.iterations = iterations;

	// Uncertainty: the weights are relative inverse variances (each tone's
	// excitation power), so the residual sets their scale.  Each tone is two real
	// residuals, less the two fitted parameters.  Covariance = s^2 * A^-1.
	// With beta at 0 the cost doesn't depend on tau at all: A is singular, and
	// tau is undetermined (NaN) rather than certain.
	int dof = 2 * f.n - 2;
	float s2 = dof > 0 ? cur.cost / dof : 0;
	float det = cur.a[0][0] * cur.a[1][1] - cur.a[0][1] * cur.a[0][1];
	if (det > 1e-6f * cur.a[0][0] * cur.a[1][1] && det > 0) {
		float varU = s2 * cur.a[1][1] / det;
		float varB = s2 * cur.a[0][0] / det;
		float cov = -s2 * cur.a[0][1] / det;
		result.tauSigma = result.tau * sqrtf(varU);
		result.betaSigma = sqrtf(varB);
		result.correlation = (varU > 0 && varB > 0) ? cov / sqrtf(varU * varB) : 0;
	} else {
		result.tauSigma = NAN;
		result.betaSigma = cur.a[1][1] > 0 ? sqrtf(s2 / cur.a[1][1]) : NAN;
		result.correlation = 0;
	}
	return result;
}

// Each sensor's summed response to cuts on cylinders it doesn't see, and their
// count.  Static rather than members: the engine's memory has no room for them.
static float s_tailSum[WallFuelTuner::MAX_SENSORS][WallFuelTuner::CUT_BINS];
static uint16_t s_tailCuts[WallFuelTuner::MAX_SENSORS];

void WallFuelTuner::setFixedMap(const CylinderMap* map) {
	if (m_state != State::Idle) {
		return;
	}
	m_useFixedMap = map != nullptr;
	if (map) {
		m_fixedMap = *map;
	}
}

void WallFuelTuner::reset() {
	m_state = State::Idle;
	m_fuelMult = 1;
	m_hasResult = false;
	m_elapsedS = 0;
	m_pendingCut = -1;
	m_cutDone = false;
	m_slot = -1;
	m_mapSlots = 0;
	m_totalSlots = 0;
	m_slotCylinder = -1;
	m_slotCut = false;
	m_missedCuts = 0;
	m_shapeCylinderCount = 0;
	m_badLambdaCount = 0;
	m_rpmMin = 1e9f;
	m_rpmMax = 0;
	m_rpmSum = 0;
	m_rpmCount = 0;

	for (int c = 0; c < MAX_CYLINDER_COUNT; c++) {
		m_lastInjectionS[c] = -1;
		m_cutCount[c] = 0;
		for (int s = 0; s < MAX_SENSORS; s++) {
			m_cutArea[c][s] = 0;
		}
	}

	for (int s = 0; s < MAX_SENSORS; s++) {
		for (int k = 0; k < STAIR_STEPS; k++) {
			m_stairSum[k][s] = 0;
			m_stairCount[k][s] = 0;
		}
		m_slotArea[s] = 0;
		m_baseSum[s] = 0;
		m_baseCount[s] = 0;
		m_baseline[s] = 0;
		m_feedMask[s] = 0;
		m_mainMask[s] = 0;
		m_pathCuts[s] = 0;
		m_spikeStart[s] = 0;
		m_spikeEnd[s] = 0;
		s_tailCuts[s] = 0;
		for (int b = 0; b < CUT_BINS; b++) {
			s_tailSum[s][b] = 0;
		}
		for (int b = 0; b < CUT_BINS; b++) {
			m_pathSum[s][b] = 0;
		}
		for (int k = 0; k < MAX_TONES; k++) {
			m_yc[s][k] = 0;
			m_ys[s][k] = 0;
		}
		m_toneLambdaSum[s] = 0;
		m_toneCount[s] = 0;
		m_result[s] = {};
	}

	for (int k = 0; k < MAX_TONES; k++) {
		m_uc[k] = 0;
		m_us[k] = 0;
	}
}

float WallFuelTuner::now() const {
	return m_elapsedS + m_runTimer.getElapsedSeconds();
}

void WallFuelTuner::begin(float amplitude, float periodS, int periods, Mode mode) {
	if (m_state != State::Idle) {
		efiPrintf("wwtune: already running, ignoring");
		return;
	}

	// Only the inputs reading now: one that's configured but has no sensor or
	// controller behind it never reads, and would only count as bad samples.
	bool anySensor = false;
	char* p = m_line;
	char* end = m_line + sizeof(m_line);
	for (int s = 0; s < MAX_SENSORS; s++) {
		m_hasSensor[s] = Sensor::get(lambdaSensors[s]).Valid;
		anySensor |= m_hasSensor[s];
		if (m_hasSensor[s]) {
			appendText(p, end, " ");
			appendFixed(p, end, s + 1, 0);
		}
	}
	if (!anySensor) {
		efiPrintf("wwtune: ABORT - no lambda sensor reading");
		return;
	}

	float rpm = Sensor::getOrZero(SensorType::Rpm);
	if (rpm < 400 || rpm > 4000) {
		efiPrintf("wwtune: ABORT - need steady running RPM in 400..4000 (got %d)", (int)rpm);
		return;
	}

	// m_feedMask is 16 bits
	m_cylinderCount = std::min({(int)engine->engineState.cylinderCount, (int)MAX_CYLINDER_COUNT, 16});

	reset();
	m_amplitude = amplitude;
	m_periodS = periodS;
	m_periods = periods;
	m_mode = mode;
	m_mapSlots = m_useFixedMap ? 0 : m_cylinderCount * MAP_CUTS_PER_CYL;

	m_runTimer.reset();
	m_elapsedS = 0;
	enterPhase(Phase::LeadIn, 0);
	m_state = State::Collecting;

	efiPrintf(
			"wwtune: START amp=%.1f%% %s, period %.1fs x %d, lambda%s. Hold the engine steady for ~%d s.",
			amplitude * 100,
			mode == Mode::Square ? "square" : "multisine",
			periodS,
			periods,
			m_line,
			(int)((1 + STAIR_STEPS + periods) * periodS + (1 + m_mapSlots + SHAPE_CUTS_PER_SENSOR * 2) * CUT_PERIOD_S));
}

void WallFuelTuner::start(float amplitude, float halfPeriodMs, int periods) {
	// Apply defaults for zero/garbage arguments
	if (amplitude <= 0 || amplitude > 0.5f) {
		amplitude = 0.06f;
	}
	if (halfPeriodMs <= 0) {
		halfPeriodMs = 1500;
	}
	if (periods <= 1) {
		periods = 10;
	}

	float periodS = 2 * halfPeriodMs / 1000;
	if (periodS < 0.5f) {
		efiPrintf("wwtune: ABORT - halfPeriod too short");
		return;
	}

	begin(amplitude, periodS, periods, Mode::Square);
}

void WallFuelTuner::startMultisine(float amplitude, int periods) {
	if (amplitude <= 0 || amplitude > 0.5f) {
		amplitude = 0.06f;
	}
	if (periods <= 1) {
		periods = 4;
	}

	begin(amplitude, MS_BASE_PERIOD_S, periods, Mode::Multisine);
}

// Pick the step 3 tones, all below maxHz, and scale the excitation.
//
// Every tone is an odd harmonic of the base period.  lambda is proportional to
// 1/fuel, so the perturbation's square makes products at the sums and
// differences of tone pairs; for odd harmonics those are even harmonics, which
// are orthogonal to every tone.  And there's nothing above maxHz to alias onto
// the tones when a sensor sees a cylinder only once per cycle.
void WallFuelTuner::setupTones(float maxHz) {
	m_nTones = 0;

	if (m_mode == Mode::Square) {
		// A square wave's Fourier series, cut off at maxHz.
		for (int k = 1; m_nTones < MAX_TONES; k += 2) {
			float f = k / m_periodS;
			if (f > maxHz) {
				break;
			}
			m_freq[m_nTones] = f;
			m_toneAmp[m_nTones] = 1.0f / k;
			m_tonePhase[m_nTones] = 0;
			m_nTones++;
		}
	} else {
		// Equal amplitudes, spaced roughly evenly in log frequency, with a
		// quadratic (Schroeder-style) phase schedule to keep the crest factor low.
		static const int harmonics[] = {1, 3, 5, 9, 15, 23, 35, 55};
		for (int h : harmonics) {
			float f = h / m_periodS;
			if (f > maxHz || m_nTones >= MAX_TONES) {
				break;
			}
			m_freq[m_nTones] = f;
			m_toneAmp[m_nTones] = 1;
			m_tonePhase[m_nTones] = CONST_PI * m_nTones * m_nTones / efi::size(harmonics);
			m_nTones++;
		}
	}

	// Scale so the peak excursion equals the requested amplitude, keeping the
	// perturbation within the linear range.
	m_toneScale = 1;
	float peak = 0;
	constexpr int steps = 2000;
	for (int i = 0; i <= steps; i++) {
		peak = std::max(peak, std::abs(excitation(m_periodS * i / steps)));
	}
	m_toneScale = (peak > 1e-6f) ? (m_amplitude / peak) : 0;
}

// Step 3 fuel perturbation (fraction) at time t into the tone phase.
float WallFuelTuner::excitation(float t) const {
	float sum = 0;
	for (int k = 0; k < m_nTones; k++) {
		sum += m_toneAmp[k] * sinf(2 * CONST_PI * m_freq[k] * t + m_tonePhase[k]);
	}
	return m_toneScale * sum;
}

void WallFuelTuner::onInjection(int cylinderIndex) {
	if (m_state != State::Collecting || cylinderIndex < 0 || cylinderIndex >= m_cylinderCount) {
		return;
	}
	m_lastInjectionS[cylinderIndex] = now();
}

bool WallFuelTuner::shouldSkipSpark(int cylinderIndex) {
	if (m_state != State::Collecting || m_pendingCut != cylinderIndex) {
		return false;
	}

	// Time the response from the injection that filled this charge.  Without one
	// seen recently, the cut can't be timed: record it as unusable.
	float t = now();
	float inj = m_lastInjectionS[cylinderIndex];
	float cycle = 120 / std::max(Sensor::getOrZero(SensorType::Rpm), 100.0f);
	m_cutRefS = (inj >= 0 && t - inj < 1.5f * cycle) ? inj : -1;
	m_pendingCut = -1;
	m_cutDone = true;
	return true;
}

float WallFuelTuner::getCutResponse(int cylinderIndex, int sensor) const {
	float maxArea = 0;
	for (int c = 0; c < m_cylinderCount; c++) {
		if (m_cutCount[c] > 0) {
			maxArea = std::max(maxArea, m_cutArea[c][sensor] / m_cutCount[c]);
		}
	}
	if (maxArea <= 0 || m_cutCount[cylinderIndex] == 0) {
		return 0;
	}
	return m_cutArea[cylinderIndex][sensor] / m_cutCount[cylinderIndex] / maxArea;
}

void WallFuelTuner::enterPhase(Phase phase, float t) {
	m_phase = phase;
	m_phaseStart = t;
	m_winRpmMin = 1e9f;
	m_winRpmMax = 0;
}

// " lambda 1.002 0.998 rpm 890..905" for the sensors in use, then restart the
// rpm window.
const char* WallFuelTuner::status(const float* values, int decimals, const char* label) {
	char* p = m_line;
	char* end = m_line + sizeof(m_line);
	appendText(p, end, label);
	for (int s = 0; s < MAX_SENSORS; s++) {
		if (m_hasSensor[s]) {
			appendFixed(p, end, values[s], decimals);
		}
	}
	appendText(p, end, "  rpm");
	appendFixed(p, end, m_winRpmMin > m_winRpmMax ? NAN : m_winRpmMin, 0);
	appendText(p, end, "..");
	appendFixed(p, end, m_winRpmMax, 0);
	m_winRpmMin = 1e9f;
	m_winRpmMax = 0;
	return m_line;
}

void WallFuelTuner::onFastCallback() {
	if (m_state != State::Collecting) {
		m_fuelMult = 1;
		return;
	}

	// Accumulate per callback: a Timer saturates after 2^32 ticks, shorter than
	// this test in some builds.
	float dt = m_runTimer.getElapsedSecondsAndReset(getTimeNowNt());
	m_elapsedS += dt;
	float t = m_elapsedS;

	float lambda[MAX_SENSORS];
	for (int s = 0; s < MAX_SENSORS; s++) {
		lambda[s] = NAN;
		if (!m_hasSensor[s]) {
			continue;
		}
		auto l = Sensor::get(lambdaSensors[s]);
		if (l) {
			lambda[s] = l.Value;
		} else {
			m_badLambdaCount++;
		}
	}

	float rpm = Sensor::getOrZero(SensorType::Rpm);
	m_rpmMin = std::min(m_rpmMin, rpm);
	m_rpmMax = std::max(m_rpmMax, rpm);
	m_rpmSum += rpm;
	m_rpmCount++;
	m_winRpmMin = std::min(m_winRpmMin, rpm);
	m_winRpmMax = std::max(m_winRpmMax, rpm);

	switch (m_phase) {
		case Phase::LeadIn:
			m_fuelMult = 1;
			if (t - m_phaseStart >= m_periodS) {
				efiPrintf("wwtune: [%5.1fs] %s", t, status(lambda, 3, "lead-in done: lambda"));
				efiPrintf(
						"wwtune: [%5.1fs] step 1 - gain: fuel 100/110/90/105/95/100 %%, %.1f s each, averaging the "
						"second half",
						t,
						m_periodS);
				enterPhase(Phase::Staircase, t);
				m_stairStep = 0;
			}
			break;
		case Phase::Staircase:
			staircaseStep(t, lambda);
			break;
		case Phase::Cuts:
			cutStep(t, dt, lambda);
			break;
		case Phase::Tones:
			toneStep(t, lambda);
			break;
	}
}

void WallFuelTuner::staircaseStep(float t, const float* lambda) {
	// Non-monotonic, so slow drift doesn't look like slope; the return to 100 %
	// measures what drift there is.
	static constexpr float levels[STAIR_STEPS] = {1.0f, 1.1f, 0.9f, 1.05f, 0.95f, 1.0f};

	float stepLen = m_periodS;
	float into = t - m_phaseStart;
	int k = (int)(into / stepLen);

	if (k != m_stairStep) {
		// report the step just finished
		int done = m_stairStep;
		float mean[MAX_SENSORS];
		for (int s = 0; s < MAX_SENSORS; s++) {
			mean[s] = m_stairCount[done][s] > 0 ? m_stairSum[done][s] / m_stairCount[done][s] : NAN;
		}
		efiPrintf(
				"wwtune: [%5.1fs]   step %d/%d at %d%%: %s",
				t,
				done + 1,
				STAIR_STEPS,
				(int)lroundf(100 * levels[done]),
				status(mean, 3, "lambda"));
		m_stairStep = k;
	}

	if (k >= STAIR_STEPS) {
		m_fuelMult = 1;
		enterPhase(Phase::Cuts, t);
		m_slot = -1;
		if (m_useFixedMap) {
			efiPrintf("wwtune: [%5.1fs] step 2 - exhaust path: spark cuts, with the fixed cylinder map", t);
		} else {
			efiPrintf(
					"wwtune: [%5.1fs] step 2 - exhaust path: mapping with %d spark cuts (%d per cylinder), one every "
					"%.1f s",
					t,
					m_mapSlots,
					MAP_CUTS_PER_CYL,
					CUT_PERIOD_S);
		}
		return;
	}

	m_fuelMult = levels[k];

	// Average over the second half of each step, once the film and sensor have settled.
	if (into - k * stepLen < 0.5f * stepLen) {
		return;
	}
	for (int s = 0; s < MAX_SENSORS; s++) {
		if (!std::isnan(lambda[s])) {
			m_stairSum[k][s] += lambda[s];
			m_stairCount[k][s]++;
		}
	}
}

void WallFuelTuner::startCutSlot(int slot) {
	m_slot = slot;
	m_slotCut = false;
	m_slotUntimed = false;
	m_cutDone = false;
	for (int s = 0; s < MAX_SENSORS; s++) {
		m_baseline[s] = m_baseCount[s] > 0 ? m_baseSum[s] / m_baseCount[s] : NAN;
		m_baseSum[s] = 0;
		m_baseCount[s] = 0;
		m_slotArea[s] = 0;
	}

	if (slot == 0) {
		// collects only the baseline for slot 1
		m_slotCylinder = -1;
		m_pendingCut = -1;
		return;
	}

	if (slot <= m_mapSlots) {
		// interleave the cylinders so drift is spread over all of them
		m_slotCylinder = (slot - 1) % m_cylinderCount;
	} else {
		m_slotCylinder = m_shapeCylinders[(slot - m_mapSlots - 1) % m_shapeCylinderCount];
	}
	m_pendingCut = m_slotCylinder;
}

void WallFuelTuner::endCutSlot() {
	if (m_slotCylinder < 0) {
		return;
	}

	bool shape = m_slot > m_mapSlots;
	int number = shape ? m_slot - m_mapSlots : m_slot;
	int total = shape ? m_totalSlots - m_mapSlots : m_mapSlots;

	if (!m_slotCut) {
		efiPrintf(
				"wwtune: [%5.1fs]   %s cut %d/%d cyl %d: MISSED - %s",
				m_elapsedS,
				shape ? "shape" : "map",
				number,
				total,
				m_slotCylinder + 1,
				m_slotUntimed ? "spark skipped, but no injection seen for this cylinder to time it from"
							  : "the spark was never skipped (is the cylinder firing?)");
		m_pendingCut = -1;
		m_missedCuts++;
		return;
	}

	// areas in lambda * ms, against the baseline before the cut
	float areaMs[MAX_SENSORS];
	for (int s = 0; s < MAX_SENSORS; s++) {
		areaMs[s] = 1000 * m_slotArea[s];
	}
	efiPrintf(
			"wwtune: [%5.1fs]   %s cut %d/%d cyl %d: %s",
			m_elapsedS,
			shape ? "shape" : "map",
			number,
			total,
			m_slotCylinder + 1,
			status(areaMs, 1, "area (lambda*ms)"));

	int c = m_slotCylinder;
	for (int s = 0; s < MAX_SENSORS; s++) {
		m_cutArea[c][s] += m_slotArea[s];
	}
	m_cutCount[c]++;

	if (m_slot > m_mapSlots) {
		for (int s = 0; s < MAX_SENSORS; s++) {
			if (m_feedMask[s] & (1 << c)) {
				m_pathCuts[s]++;
			} else if (m_feedMask[s]) {
				s_tailCuts[s]++;
			}
		}
	}
}

// After the mapping cuts: which cylinders reach each sensor, and which to cut
// for the response shapes.
void WallFuelTuner::finishMap() {
	uint16_t shapeMask = 0;
	int minFeed = MAX_CYLINDER_COUNT;

	for (int s = 0; s < MAX_SENSORS; s++) {
		m_feedMask[s] = 0;
		m_mainMask[s] = 0;
		if (!m_hasSensor[s]) {
			continue;
		}

		char* p = m_line;
		char* end = m_line + sizeof(m_line);
		if (m_useFixedMap) {
			uint16_t cylinders = (1 << m_cylinderCount) - 1;
			m_feedMask[s] = m_fixedMap.feed[s] & cylinders;
			m_mainMask[s] = m_fixedMap.main[s] & m_feedMask[s];
			if (!m_feedMask[s]) {
				continue;
			}
			// "cyl 2* 3", * mainly feeds it
			for (int c = 0; c < m_cylinderCount; c++) {
				if (m_feedMask[s] & (1 << c)) {
					appendText(p, end, " ");
					appendFixed(p, end, c + 1, 0);
					appendText(p, end, (m_mainMask[s] & (1 << c)) ? "*" : "");
				}
			}
			efiPrintf("wwtune: lambda %d, fixed map, cylinders (* feeds it mainly):%s", s + 1, m_line);
		} else {
			// A sensor with no clear lean pulse from any cut is unusable.
			float maxArea = 0;
			for (int c = 0; c < m_cylinderCount; c++) {
				if (m_cutCount[c] > 0) {
					maxArea = std::max(maxArea, m_cutArea[c][s] / m_cutCount[c]);
				}
			}
			if (maxArea < 1e-3f) {
				efiPrintf("wwtune: lambda %d shows no response to spark cuts, skipping it", s + 1);
				continue;
			}

			// One line per sensor: "cyl 1 10% cyl 2 100%* ...", * mainly feeds it.
			for (int c = 0; c < m_cylinderCount; c++) {
				float r = getCutResponse(c, s);
				if (r >= CONTRIB_THRESHOLD) {
					m_feedMask[s] |= 1 << c;
				}
				if (r >= MAIN_THRESHOLD) {
					m_mainMask[s] |= 1 << c;
				}
				appendFixed(p, end, 100 * r, 0);
				appendText(p, end, (m_mainMask[s] & (1 << c)) ? "%*" : "%");
			}
			efiPrintf(
					"wwtune: lambda %d, cut response of cyl 1..%d as %% of the largest (* feeds it):%s",
					s + 1,
					m_cylinderCount,
					m_line);
		}

		int feeds = 0;
		uint16_t mismatch = 0;
		for (int c = 0; c < m_cylinderCount; c++) {
			feeds += (m_feedMask[s] >> c) & 1;
			if ((m_mainMask[s] & (1 << c)) && engineConfiguration->cylinderBankSelect[c] != s) {
				mismatch |= 1 << c;
			}
		}
		if (mismatch) {
			efiPrintf(
					"wwtune:   NOTE lambda %d's cylinders don't match their closed loop bank setting "
					"(cylinderBankSelect)",
					s + 1);
		}

		shapeMask |= m_feedMask[s];
		minFeed = std::min(minFeed, feeds);
	}

	m_shapeCylinderCount = 0;
	for (int c = 0; c < m_cylinderCount; c++) {
		if (shapeMask & (1 << c)) {
			m_shapeCylinders[m_shapeCylinderCount++] = c;
		}
	}

	// Equal cuts on every cylinder that reaches a sensor, so each sensor's summed
	// response weights its cylinders the way the fuel tones do.
	int cutsPerCylinder = minFeed > 0 ? (SHAPE_CUTS_PER_SENSOR + minFeed - 1) / minFeed : 0;
	m_totalSlots = m_mapSlots + m_shapeCylinderCount * cutsPerCylinder;

	if (m_shapeCylinderCount > 0) {
		efiPrintf(
				"wwtune: [%5.1fs] exhaust path shape: %d cuts on each of %d cylinders, ~%d s",
				m_elapsedS,
				cutsPerCylinder,
				m_shapeCylinderCount,
				(int)(m_shapeCylinderCount * cutsPerCylinder * CUT_PERIOD_S));
	}
}

void WallFuelTuner::cutStep(float t, float dt, const float* lambda) {
	m_fuelMult = 1;

	int slot = (int)((t - m_phaseStart) / CUT_PERIOD_S);
	if (slot != m_slot) {
		endCutSlot();

		if (slot == m_mapSlots + 1) {
			finishMap();
			if (m_shapeCylinderCount == 0) {
				efiPrintf("wwtune: FAIL - no lambda sensor responded to the spark cuts");
				reset();
				return;
			}
		}

		if (slot > m_mapSlots && slot > m_totalSlots) {
			// Cuts done: the rest of this slot settles before the tones, with their
			// frequencies capped by how often the slowest sensor sees a cylinder.
			float rpm = m_rpmSum / m_rpmCount;
			int minFeed = MAX_CYLINDER_COUNT;
			for (int s = 0; s < MAX_SENSORS; s++) {
				if (m_mainMask[s]) {
					int n = 0;
					for (int c = 0; c < m_cylinderCount; c++) {
						n += (m_mainMask[s] >> c) & 1;
					}
					minFeed = std::min(minFeed, n);
				}
			}
			// One exhaust pulse per cylinder per cycle: rpm / 120 pulses per second
			// per cylinder.  Uneven firing in a bank (crossplane V8) makes this
			// optimistic for multi-cylinder sensors.
			float nyquist = minFeed * rpm / 240;
			setupTones(std::min(MAX_TONE_HZ, 0.9f * nyquist));
			if (m_nTones < 2) {
				efiPrintf("wwtune: FAIL - fewer than 2 tones below %.1f Hz; use a shorter half period", 0.9f * nyquist);
				reset();
				return;
			}
			efiPrintf(
					"wwtune: [%5.1fs] step 3 - film: %s, %d tones %.2f..%.2f Hz (limit %.2f Hz: %d cylinder(s) per "
					"sensor at %d rpm), %d periods of %.1f s, the first discarded",
					t,
					m_mode == Mode::Square ? "square wave" : "multisine",
					m_nTones,
					m_freq[0],
					m_freq[m_nTones - 1],
					0.9f * nyquist,
					minFeed,
					(int)rpm,
					m_periods,
					m_periodS);
			enterPhase(Phase::Tones, t);
			m_tonePeriod = 0;
			for (int s = 0; s < MAX_SENSORS; s++) {
				m_periodSum[s] = 0;
				m_periodCount[s] = 0;
			}
			return;
		}

		startCutSlot(slot);
	}

	if (m_cutDone) {
		m_cutDone = false;
		if (m_cutRefS >= 0) {
			m_slotCut = true;
			m_slotRefS = m_cutRefS;
		} else {
			m_slotUntimed = true;
		}
	}

	float into = t - m_phaseStart - slot * CUT_PERIOD_S;
	bool shape = m_slot > m_mapSlots;

	for (int s = 0; s < MAX_SENSORS; s++) {
		if (std::isnan(lambda[s])) {
			continue;
		}

		// baseline for the next slot
		if (into >= CUT_PERIOD_S - CUT_BASELINE_S) {
			m_baseSum[s] += lambda[s];
			m_baseCount[s]++;
		}

		if (!m_slotCut || std::isnan(m_baseline[s])) {
			continue;
		}

		float sinceRef = t - m_slotRefS;
		if (sinceRef < 0 || sinceRef >= CUT_BINS * CUT_BIN_S) {
			continue;
		}

		float v = lambda[s] - m_baseline[s];
		m_slotArea[s] += v * dt;

		if (shape && m_feedMask[s]) {
			// Mean deviation in each bin.  Bins before the cut was decided stay
			// zero, correctly: the charge hadn't left the cylinder yet.  A cut on a
			// cylinder this sensor doesn't see goes to its tail estimate.
			int bin = (int)(sinceRef / CUT_BIN_S);
			if (m_feedMask[s] & (1 << m_slotCylinder)) {
				m_pathSum[s][bin] += v * dt / CUT_BIN_S;
			} else {
				s_tailSum[s][bin] += v * dt / CUT_BIN_S;
			}
		}
	}
}

void WallFuelTuner::toneStep(float t, const float* lambda) {
	float into = t - m_phaseStart;

	int period = (int)(into / m_periodS);
	if (period != m_tonePeriod) {
		float mean[MAX_SENSORS];
		for (int s = 0; s < MAX_SENSORS; s++) {
			mean[s] = m_periodCount[s] > 0 ? m_periodSum[s] / m_periodCount[s] : NAN;
			m_periodSum[s] = 0;
			m_periodCount[s] = 0;
		}
		efiPrintf(
				"wwtune: [%5.1fs]   period %d/%d%s: %s",
				t,
				m_tonePeriod + 1,
				m_periods,
				m_tonePeriod == 0 ? " (settling, discarded)" : "",
				status(mean, 3, "mean lambda"));
		m_tonePeriod = period;
	}

	if (into >= m_periods * m_periodS) {
		// done collecting, hand off to the fit (runs in slow callback)
		m_fuelMult = 1;
		m_state = State::Fit;
		m_reportIndex = 0;
		efiPrintf("wwtune: [%5.1fs] collection done, fuel back to normal; fitting", t);
		return;
	}

	for (int s = 0; s < MAX_SENSORS; s++) {
		if (!std::isnan(lambda[s])) {
			m_periodSum[s] += lambda[s];
			m_periodCount[s]++;
		}
	}

	float u = excitation(into);
	m_fuelMult = 1 + u;

	// Discard the first period: the plant starts from a non-periodic state.
	if (into < m_periodS) {
		return;
	}

	// Quadrature-correlate both the known input u and each lambda against each
	// tone.  Forming H = Y/U later cancels the (identical) sample timing, so
	// callback jitter and the cos/sin convention don't matter.
	for (int k = 0; k < m_nTones; k++) {
		float theta = 2 * CONST_PI * m_freq[k] * into;
		float c = cosf(theta);
		float sn = sinf(theta);
		m_uc[k] += u * c;
		m_us[k] += u * sn;
		for (int s = 0; s < MAX_SENSORS; s++) {
			if (!std::isnan(lambda[s])) {
				m_yc[s][k] += lambda[s] * c;
				m_ys[s][k] += lambda[s] * sn;
			}
		}
	}

	for (int s = 0; s < MAX_SENSORS; s++) {
		if (!std::isnan(lambda[s])) {
			m_toneLambdaSum[s] += lambda[s];
			m_toneCount[s]++;
		}
	}
}

// The fits and the report are spread over slow callbacks: these run in the
// main loop, which nothing else gets to run while they do, and the console
// drops lines once its few line buffers fill.
void WallFuelTuner::onSlowCallback() {
	if (m_state == State::Fit) {
		if (m_reportIndex < MAX_SENSORS) {
			fitSensor(m_reportIndex++);
		} else {
			m_hasResult = true;
			m_state = State::Report;
			m_reportIndex = 0;
		}
	} else if (m_state == State::Report) {
		for (int i = 0; i < REPORT_LINES_PER_CALLBACK; i++) {
			if (!reportLine(m_reportIndex++)) {
				m_state = State::Idle;
				break;
			}
		}
	}
}

void WallFuelTuner::onEngineStop() {
	// Once collection is done, the fit and report don't need the engine.
	if (m_state == State::Collecting) {
		static const char* const phases[] = {"lead-in", "staircase", "spark cuts", "tones"};
		efiPrintf("wwtune: aborted - engine stopped during %s, %.1f s in", phases[(int)m_phase], m_elapsedS);
		reset();
	}
}

// Measured fuel -> lambda response at tone k: -(Y/U)/lambdaMean.  Y and U use
// the e^{-j theta} convention (real = sum*cos, imag = -sum*sin).  The negation
// maps "lambda falls as fuel rises" to a positive gain, and dividing by
// lambdaMean turns lambda into the dimensionless fuel fraction.
void WallFuelTuner::measuredResponse(int s, int k, float& re, float& im) const {
	cf Y(m_yc[s][k], -m_ys[s][k]);
	cf U(m_uc[k], -m_us[k]);
	cf H = -(Y / U) / m_result[s].lambdaMean;
	re = H.real();
	im = H.imag();
}

// The exhaust path's response at tone k: the cut's lean spike normalized to
// unit area, times the staircase gain.
void WallFuelTuner::pathResponse(int s, int k, float& re, float& im) const {
	float w = 2 * CONST_PI * m_freq[k];
	float area = 0;
	cf P = 0;
	for (int b = m_spikeStart[s]; b < m_spikeEnd[s]; b++) {
		float v = pathBin(s, b) * CUT_BIN_S;
		area += v;
		P += v * std::polar(1.0f, -w * (b + 0.5f) * CUT_BIN_S);
	}
	P *= m_result[s].gain / area;
	re = P.real();
	im = P.imag();
}

// The tail estimate at bin b: the mean response to cuts on cylinders sensor s
// doesn't see, 0 with too few of them.
float WallFuelTuner::tailBin(int s, int b) const {
	return s_tailCuts[s] >= MIN_TAIL_CUTS ? s_tailSum[s][b] / s_tailCuts[s] : 0;
}

// Sensor s's mean response to cuts on its own cylinders at bin b, less the tail.
float WallFuelTuner::pathBin(int s, int b) const {
	return m_pathSum[s][b] / m_pathCuts[s] - tailBin(s, b);
}

float WallFuelTuner::cycleSeconds() const {
	float rpmMean = m_rpmSum / std::max(m_rpmCount, (uint32_t)1);
	return 120 / std::max(rpmMean, 100.0f);
}

void WallFuelTuner::fitSensor(int s) {
	SensorResult& r = m_result[s];
	r = {};
	if (!m_hasSensor[s]) {
		return;
	}
	if (!m_feedMask[s] || m_pathCuts[s] == 0 || m_toneCount[s] == 0) {
		efiPrintf("wwtune: lambda %d - not measured (no cylinders mapped to it, or no lambda readings)", s + 1);
		return;
	}
	r.feedMask = m_feedMask[s];
	r.mainMask = m_mainMask[s];

	// Step 1: gain, from ln(lambda) against ln(fuel) over the staircase.
	static constexpr float levels[STAIR_STEPS] = {1.0f, 1.1f, 0.9f, 1.05f, 0.95f, 1.0f};
	float lnL[STAIR_STEPS];
	for (int k = 0; k < STAIR_STEPS; k++) {
		if (m_stairCount[k][s] == 0) {
			efiPrintf("wwtune: lambda %d - no staircase data", s + 1);
			return;
		}
		lnL[k] = logf(m_stairSum[k][s] / m_stairCount[k][s]);
	}
	float sx = 0, sy = 0, sxx = 0, sxy = 0;
	for (int k = 0; k < STAIR_STEPS; k++) {
		float x = logf(levels[k]);
		sx += x;
		sy += lnL[k];
		sxx += x * x;
		sxy += x * lnL[k];
	}
	r.gain = -(STAIR_STEPS * sxy - sx * sy) / (STAIR_STEPS * sxx - sx * sx);
	float ln100 = 0.5f * (lnL[0] + lnL[5]);
	r.gainRich = -(lnL[1] - ln100) / logf(1.1f);
	r.gainLean = -(lnL[2] - ln100) / logf(0.9f);
	r.drift = lnL[5] - lnL[0];

	// Step 2: the exhaust path is the lean spike the unburned charge makes: the
	// bins around the peak until the response first falls to the baseline.  What
	// comes after isn't the path.  On a real engine the cut also dips the rpm,
	// and with it the airmass estimate, so every cylinder can run rich for a
	// second afterwards.  Left in, that tail cancels part of the spike's area and
	// drags its centroid, so the path comes out meaningless.  And it starts
	// under the spike, so first subtract it where it can be measured: cuts on
	// cylinders this sensor doesn't see show the tail alone.
	auto bin = [&](int b) { return pathBin(s, b); };
	int peak = 0;
	for (int b = 1; b < CUT_BINS; b++) {
		if (bin(b) > bin(peak)) {
			peak = b;
		}
	}
	if (bin(peak) <= 0) {
		efiPrintf("wwtune: lambda %d - no lean spike from the spark cuts", s + 1);
		return;
	}
	int start = peak;
	while (start > 0 && bin(start - 1) > 0) {
		start--;
	}
	int end = peak + 1;
	while (end < CUT_BINS && bin(end) > 0) {
		end++;
	}
	m_spikeStart[s] = start;
	m_spikeEnd[s] = end;

	float area = 0, moment = 0, tail = 0;
	for (int b = 0; b < CUT_BINS; b++) {
		float v = bin(b) * CUT_BIN_S;
		if (b < start) {
			continue;
		} else if (b < end) {
			area += v;
			moment += v * (b + 0.5f) * CUT_BIN_S;
		} else {
			tail += v;
		}
	}
	r.pathDelay = moment / area;
	r.tailRatio = tail / area;
	if (s_tailCuts[s] >= MIN_TAIL_CUTS) {
		float removed = 0;
		for (int b = 0; b < CUT_BINS; b++) {
			removed += tailBin(s, b) * CUT_BIN_S;
		}
		r.tailRemoved = removed / area;
		r.tailCuts = s_tailCuts[s];
	}

	// Step 3: the measured response and the path's at each tone.  Each tone is
	// weighted by its excitation power, so weak square wave harmonics count for
	// less.
	r.lambdaMean = m_toneLambdaSum[s] / m_toneCount[s];
	// Static, not on the main loop's small stack, nor a member: the engine's
	// memory has no room for it.
	static struct {
		float hRe[MAX_TONES];
		float hIm[MAX_TONES];
		float pRe[MAX_TONES];
		float pIm[MAX_TONES];
		float weight[MAX_TONES];
	} in;
	for (int k = 0; k < m_nTones; k++) {
		measuredResponse(s, k, in.hRe[k], in.hIm[k]);
		pathResponse(s, k, in.pRe[k], in.pIm[k]);
		in.weight[k] = std::norm(cf(m_uc[k], m_us[k]));
	}

	float cycleSec = cycleSeconds();
	r.fit = fitWallFilm(m_freq, in.hRe, in.hIm, in.pRe, in.pIm, in.weight, m_nTones, cycleSec);
	r.valid = true;

	if (m_rpmMax - m_rpmMin > RPM_RANGE_LIMIT) {
		r.problems |= PROBLEM_RPM_MOVED;
	}
	if (r.fit.tau >= 0.99f * TAU_MAX || r.fit.tau <= 1.01f * TAU_MIN) {
		r.problems |= PROBLEM_TAU_AT_LIMIT;
	}
	if (!(r.fit.tauSigma <= 0.25f * r.fit.tau)) {
		r.problems |= PROBLEM_TAU_UNDETERMINED;
	}
	if (!(r.fit.rmsResidual <= MAX_FIT_RMS)) {
		r.problems |= PROBLEM_POOR_FIT;
	}
	if (r.tailRatio < -MAX_TAIL_RATIO) {
		r.problems |= PROBLEM_RICH_TAIL;
	}
}

// Print report line i; false once past the end.
bool WallFuelTuner::reportLine(int i) {
	if (i == 0) {
		efiPrintf("wwtune: ===== RESULT (%s) =====", m_mode == Mode::Square ? "square" : "multisine");
		return true;
	}
	if (i == 1) {
		efiPrintf(
				"wwtune: rpm %d..%d  CLT %d  MAP %d  badLambda=%lu  missedCuts=%lu",
				(int)m_rpmMin,
				(int)m_rpmMax,
				(int)Sensor::getOrZero(SensorType::Clt),
				(int)Sensor::getOrZero(SensorType::Map),
				(unsigned long)m_badLambdaCount,
				(unsigned long)m_missedCuts);
		if (m_rpmMax - m_rpmMin > RPM_RANGE_LIMIT) {
			efiPrintf(
					"wwtune: WARNING rpm moved %d - airflow not constant, result suspect", (int)(m_rpmMax - m_rpmMin));
		}
		return true;
	}
	i -= 2;

	// Per sensor: the summary, then the detail behind it.
	for (int s = 0; s < MAX_SENSORS; s++) {
		if (!m_result[s].valid) {
			continue;
		}
		int blockLines = sensorReportLines(s);
		if (i < blockLines) {
			reportSensorLine(s, i);
			return true;
		}
		i -= blockLines;
	}

	if (i == 0) {
		efiPrintf("wwtune: ===== END =====");
		return true;
	}
	return false;
}

// The summary, the tone table, the cut response and, if one was subtracted, the
// tail.
int WallFuelTuner::sensorReportLines(int s) const {
	constexpr int summaryLines = 6;
	constexpr int binLines = 1 + CUT_BINS / 8;
	return summaryLines + 1 + m_nTones + binLines + (m_result[s].tailCuts > 0 ? binLines : 0);
}

void WallFuelTuner::reportSensorLine(int s, int i) {
	const SensorResult& r = m_result[s];

	switch (i) {
		case 0:
			efiPrintf("wwtune: --- lambda %d ---", s + 1);
			return;
		case 1:
			if (r.usable()) {
				efiPrintf("wwtune:   tau       = %.3f s +/- %.3f   (-> wwaeTau)", r.fit.tau, r.fit.tauSigma);
			} else {
				char* p = m_line;
				char* end = m_line + sizeof(m_line);
				const char* sep = " ";
				auto reason = [&](uint8_t flag, const char* text) {
					if (r.problems & flag) {
						appendText(p, end, sep);
						appendText(p, end, text);
						sep = ", ";
					}
				};
				reason(PROBLEM_RPM_MOVED, "rpm moved");
				reason(PROBLEM_TAU_AT_LIMIT, "tau at its limit");
				reason(PROBLEM_TAU_UNDETERMINED, "tau undetermined");
				reason(PROBLEM_POOR_FIT, "the film doesn't fit");
				reason(PROBLEM_RICH_TAIL, "rich after cuts");
				efiPrintf("wwtune:   tau, beta NOT USABLE:%s", m_line);
			}
			return;
		case 2:
			if (r.usable()) {
				efiPrintf("wwtune:   beta      = %.3f   +/- %.3f   (-> wwaeBeta)", r.fit.beta, r.fit.betaSigma);
			} else {
				efiPrintf(
						"wwtune:   (the fit gave tau %.3f s +/- %.3f, beta %.3f +/- %.3f; for diagnosis only)",
						r.fit.tau,
						r.fit.tauSigma,
						r.fit.beta,
						r.fit.betaSigma);
			}
			return;
		case 3:
			efiPrintf(
					"wwtune:   fit       RMS %.4f (limit %.2f), tau/beta correlation %.2f, %d LM steps",
					r.fit.rmsResidual,
					MAX_FIT_RMS,
					r.fit.correlation,
					r.fit.iterations);
			return;
		case 4:
			efiPrintf(
					"wwtune:   gain      = %.3f  (rich %.3f, lean %.3f, drift %+.1f%%; want 1.0)",
					r.gain,
					r.gainRich,
					r.gainLean,
					100 * r.drift);
			return;
		case 5:
			if (r.tailCuts > 0) {
				efiPrintf(
						"wwtune:   path      = %d ms from injection to the lean spike's centroid; after it %+d%% of "
						"its "
						"area, with a %+d%% tail subtracted (from %d cuts it doesn't see)%s",
						(int)(1000 * r.pathDelay),
						(int)(100 * r.tailRatio),
						(int)(100 * r.tailRemoved),
						r.tailCuts,
						r.tailRatio < -MAX_TAIL_RATIO ? "  WARNING still rich after a cut" : "");
			} else {
				efiPrintf(
						"wwtune:   path      = %d ms from injection to the lean spike's centroid; after it %+d%% of "
						"its "
						"area%s",
						(int)(1000 * r.pathDelay),
						(int)(100 * r.tailRatio),
						r.tailRatio < -MAX_TAIL_RATIO
								? "  WARNING the engine runs rich after a cut: airmass following rpm?"
								: "");
			}
			return;
	}
	i -= 6;

	// The measured response, the path, the film they imply and the fitted film,
	// tone by tone: where a strange tau or beta comes from.
	if (i == 0) {
		efiPrintf("wwtune:   tone Hz: measured H | path P | film H/P | fitted film  (gain, phase deg)");
		return;
	}
	i -= 1;
	if (i < m_nTones) {
		int k = i;
		float re, im;
		measuredResponse(s, k, re, im);
		cf H(re, im);
		pathResponse(s, k, re, im);
		cf P(re, im);
		cf F = H / P;
		cf fitF = 1.0f + r.fit.beta * (filmReturn(2 * CONST_PI * m_freq[k], r.fit.tau, cycleSeconds()) - 1.0f);
		auto deg = [](cf z) { return (int)lroundf(std::arg(z) * 180 / CONST_PI); };
		efiPrintf(
				"wwtune:   %5.2f: %.3f %+4d | %.3f %+4d | %.3f %+4d | %.3f %+4d",
				m_freq[k],
				std::abs(H),
				deg(H),
				std::abs(P),
				deg(P),
				std::abs(F),
				deg(F),
				std::abs(fitF),
				deg(fitF));
		return;
	}
	i -= m_nTones;

	// The averaged cut response, less the tail, then the tail: 8 bins a line.
	static_assert(CUT_BINS % 8 == 0);
	constexpr int binLines = 1 + CUT_BINS / 8;
	bool tail = i >= binLines;
	if (tail) {
		i -= binLines;
	}
	if (i == 0) {
		if (tail) {
			efiPrintf("wwtune:   tail subtracted from it, from %d cuts on cylinders it doesn't see:", r.tailCuts);
		} else {
			efiPrintf(
					"wwtune:   cut response%s, lambda x 1000 above baseline, %d cuts, %d ms bins from injection:",
					r.tailCuts > 0 ? " less the tail" : "",
					m_pathCuts[s],
					(int)lroundf(1000 * CUT_BIN_S));
		}
		return;
	}
	int b = 8 * (i - 1);
	float row[8];
	for (int j = 0; j < 8; j++) {
		row[j] = 1000 * (tail ? tailBin(s, b + j) : pathBin(s, b + j));
	}
	efiPrintf(
			"wwtune:   %4d ms: %5.1f %5.1f %5.1f %5.1f %5.1f %5.1f %5.1f %5.1f",
			(int)lroundf(1000 * b * CUT_BIN_S),
			row[0],
			row[1],
			row[2],
			row[3],
			row[4],
			row[5],
			row[6],
			row[7]);
}
