/*
 * @file wall_fuel_tuner.h
 *
 * Experimental self-identification of the wall-wetting (fuel film) model
 * parameters tau and beta at one steady operating point.  See wall_fuel.cpp for
 * the model itself, and wall_fuel_identification.md (repo root) for the method.
 *
 * Hold the engine at a steady operating point.  The test then runs three steps
 * back to back, with closed-loop fuel and the wall-wetting correction off:
 *
 *   1. Gain: a fuel staircase (100, 110, 90, 105, 95, 100 %).  The settled lambda
 *      at each step gives each sensor's fuel->lambda gain, which should be 1 but
 *      isn't if the injector small-pulse calibration or the wideband is off.
 *   2. Exhaust path: single spark cuts.  A cut leaves the fuel film alone, so the
 *      lambda pulse it makes has been through only the exhaust and the sensor.
 *      First each cylinder is cut a few times to map which cylinders each sensor
 *      sees, then the cylinders that feed a sensor are cut more to average each
 *      sensor's response.  Each response is timed from that cylinder's
 *      injection, so it holds the injection->exhaust delay the fuel path has
 *      too.  It is normalised to unit area, since the size of a misfire's lean
 *      spike isn't calibrated.
 *   3. Film: a band-limited square wave (or multisine) fuel perturbation, odd
 *      harmonics only, all below what the sensors can sample without aliasing.
 *      Correlating lambda and the perturbation at each tone gives the measured
 *      response H(jw);
 *      dividing out gain * path leaves the film F(jw), and tau and beta are
 *      fitted to that.  F is the per-cycle model WallFuel::adjust inverts.
 *
 * Results are printed and kept in RAM; nothing is written to the configuration.
 */

#pragma once

#include "engine_module.h"

#include <atomic>

// Result of fitting the wall-film model.
struct WallModelFit {
	float tau;		   // wall film time constant, seconds (-> wwaeTau)
	float beta;		   // wall deposit fraction (-> wwaeBeta)
	float sensorTau;   // lumped lambda/exhaust lag, seconds (free sensor fit only)
	float deadTimeSec; // transport delay, seconds (free sensor fit only)
	float rmsResidual; // fit residual (normalized)

	// fitWallFilm only: one standard deviation of tau and beta, from the fit's
	// residual (tauSigma NaN when tau is undetermined, as with no film), and
	// their correlation; and the work it took.
	float tauSigma;
	float betaSigma;
	float correlation;
	int evaluations; // passes over the tones
	int iterations;	 // Levenberg-Marquardt steps after the grid
};

// Fit {tau, beta, sensorTau, deadTime} to a measured complex frequency response
// (fuel -> lambda, DC gain ~1), modelling the exhaust and sensor as a delay and
// one lag.  weight is the relative excitation power of each tone (null for
// equal weights).  cycleSec is the engine cycle at the test RPM: the film model
// is the per-cycle one that WallFuel::adjust inverts (0 for the continuous
// approximation).  Pure function, exposed for unit testing.
WallModelFit fitWallModel(
		const float* freqHz, const float* hReal, const float* hImag, const float* weight, int nFreq, float cycleSec);

// Fit {tau, beta} with the exhaust and sensor path known: pathReal/pathImag is
// its complex response at each tone, including any gain.  Pure function,
// exposed for unit testing.
WallModelFit fitWallFilm(
		const float* freqHz,
		const float* hReal,
		const float* hImag,
		const float* pathReal,
		const float* pathImag,
		const float* weight,
		int nFreq,
		float cycleSec);

class WallFuelTuner : public EngineModule {
public:
	// Most tones measured at once.
	static constexpr int MAX_TONES = 24;
	// Highest tone measured, before the per-sensor sampling limit.
	static constexpr float MAX_TONE_HZ = 6;
	// Lambda inputs considered.
	static constexpr int MAX_SENSORS = 4;

	// Multisine excitation: the period (1/f0) whose odd harmonics are the tones.
	static constexpr float MS_BASE_PERIOD_S = 10; // f0 = 0.1 Hz

	// Spark cuts: one per slot, the response recorded over CUT_BINS * CUT_BIN_S
	// from the cut cylinder's injection, the baseline taken from the end of the
	// slot before.
	static constexpr float CUT_PERIOD_S = 2;
	static constexpr float CUT_BASELINE_S = 0.4f;
	static constexpr int CUT_BINS = 64;
	static constexpr float CUT_BIN_S = 0.016f;
	static constexpr int MAP_CUTS_PER_CYL = 3;
	static constexpr int SHAPE_CUTS_PER_SENSOR = 16;

	// A cylinder contributes to a sensor if its cut response there is at least
	// CONTRIB_THRESHOLD of the largest cut response at that sensor; its response
	// is then part of the sensor's measured path, so reversion from a neighbour
	// is accounted for.  It mainly feeds the sensor above MAIN_THRESHOLD, which
	// decides the closed loop bank check and how often the sensor samples a
	// cylinder.
	static constexpr float CONTRIB_THRESHOLD = 0.05f;
	static constexpr float MAIN_THRESHOLD = 0.5f;

	// The cylinders each sensor sees, by index, when they're known rather than
	// mapped with spark cuts: feed as feedMask, main as mainMask below.
	struct CylinderMap {
		uint16_t feed[MAX_SENSORS];
		uint16_t main[MAX_SENSORS];
	};

	// A cut on a cylinder a sensor doesn't see shows only what the cut does to
	// the whole engine.  With at least this many, that is subtracted from the
	// sensor's response before its lean spike is measured.
	static constexpr int MIN_TAIL_CUTS = 4;

	// Limits past which a fit's tau and beta aren't usable.  The airflow has to
	// stay put: rpm across the whole test within RPM_RANGE_LIMIT.  The fit has to
	// match the measured film to within MAX_FIT_RMS (relative fuel->lambda
	// response, weighted RMS over the tones).
	static constexpr float RPM_RANGE_LIMIT = 250;
	static constexpr float MAX_FIT_RMS = 0.05f;
	// The engine running rich after a cut, more than this fraction of the cut's
	// lean spike: it starts under the spike too, so the path is off.  Even 5 %
	// biases beta by ~0.04.
	static constexpr float MAX_TAIL_RATIO = 0.05f;

	// Reasons a sensor's fit isn't usable (SensorResult::problems).
	static constexpr uint8_t PROBLEM_RPM_MOVED = 1 << 0;
	static constexpr uint8_t PROBLEM_TAU_AT_LIMIT = 1 << 1;
	static constexpr uint8_t PROBLEM_TAU_UNDETERMINED = 1 << 2;
	static constexpr uint8_t PROBLEM_POOR_FIT = 1 << 3;
	static constexpr uint8_t PROBLEM_RICH_TAIL = 1 << 4;

	struct SensorResult {
		bool valid;
		float gain;		// -dln(lambda)/dln(fuel) around the operating point, want ~1
		float gainRich; // the same from 100 to 110 %
		float gainLean; // the same from 100 to 90 %
		float drift;	// relative lambda change between the first and last 100 % steps
		float lambdaMean;
		uint16_t feedMask; // cylinders (by index) whose exhaust reaches this sensor
		uint16_t mainMask; // cylinders (by index) that mainly feed it
		float pathDelay;   // centroid of the cut's lean spike, from injection, seconds
		// What follows the lean spike, relative to its area: about 0 if the cut
		// only disturbs its own cylinder's exhaust, negative if the engine goes
		// rich afterwards (the airmass estimate following the rpm dip).  After
		// subtracting tailRemoved, when there were cuts to measure it.
		float tailRatio;
		// The response to cuts on cylinders this sensor doesn't see, over the
		// whole window and relative to the spike's area, subtracted from its own
		// cuts' response; and how many cuts it came from (0: nothing subtracted).
		float tailRemoved;
		int tailCuts;
		WallModelFit fit; // with the measured gain and exhaust path
		uint8_t problems; // PROBLEM_* flags; tau and beta are usable only with none

		bool usable() const {
			return valid && problems == 0;
		}
	};

	using interface_t = WallFuelTuner;

	void onFastCallback() override;
	void onSlowCallback() override;
	void onEngineStop() override;

	// Use these cylinders for each sensor, rather than mapping them with spark
	// cuts first; null to map them.  Ignored while a test runs.
	void setFixedMap(const CylinderMap* map);

	// Arm the test.  amplitude is the +/- fuel perturbation fraction for step 3
	// (e.g. 0.06), halfPeriodMs the square-wave half period (also half of each
	// staircase step), periods the number of full step 3 cycles (the first is
	// discarded for settling).  Zero arguments fall back to defaults.
	void start(float amplitude, float halfPeriodMs, int periods);

	// The same, with a multisine for step 3.
	void startMultisine(float amplitude, int periods);

	// True while the test is perturbing fuel or spark.  Consulted to disable the
	// wall-wetting correction and STFT closed-loop fuel so we measure the bare
	// open-loop plant.
	bool isActive() const {
		return m_state == State::Collecting;
	}

	// Multiplicative fuel perturbation to apply to commanded fuel, 1.0 when idle.
	float getFuelMult() const {
		return m_fuelMult;
	}

	// Called when a cylinder's injection mass is latched.  cylinderIndex is the
	// physical cylinder, 0-based.
	void onInjection(int cylinderIndex);

	// Called before scheduling a cylinder's spark; true to skip it.
	bool shouldSkipSpark(int cylinderIndex);

	// The most recent completed test, and whether there is one.
	bool hasResult() const {
		return m_hasResult;
	}

	const SensorResult& getResult(int sensor) const {
		return m_result[sensor];
	}

	// Lambda samples that weren't valid during collection, from the inputs in use.
	uint32_t getBadLambdaCount() const {
		return m_badLambdaCount;
	}

	// Mean cut response area of a cylinder at a sensor, relative to the largest
	// at that sensor (the cylinder -> sensor map).
	float getCutResponse(int cylinderIndex, int sensor) const;

private:
	enum class State {
		Idle,
		Collecting,
		Fit,	// collection done, fitting a sensor per slow callback
		Report, // printing the result a few lines per slow callback
	};

	enum class Phase {
		LeadIn,
		Staircase,
		Cuts,
		Tones,
	};

	enum class Mode {
		Square,
		Multisine,
	};

	void begin(float amplitude, float periodS, int periods, Mode mode);
	void reset();
	float now() const;
	float excitation(float t) const;
	void setupTones(float maxHz);
	void enterPhase(Phase phase, float t);
	const char* status(const float* values, int decimals, const char* label);
	void staircaseStep(float t, const float* lambda);
	void cutStep(float t, float dt, const float* lambda);
	void endCutSlot();
	void startCutSlot(int slot);
	void finishMap();
	void toneStep(float t, const float* lambda);
	void measuredResponse(int s, int k, float& re, float& im) const;
	void pathResponse(int s, int k, float& re, float& im) const;
	float pathBin(int s, int b) const;
	float tailBin(int s, int b) const;
	int sensorReportLines(int s) const;
	float cycleSeconds() const;
	void fitSensor(int s);
	bool reportLine(int i);
	void reportSensorLine(int s, int i);

	// Written last by begin() on the console's thread, read by the main loop and
	// the trigger hooks: atomic, so everything begin() set up is visible to
	// anything that sees Collecting.
	std::atomic<State> m_state = State::Idle;
	Phase m_phase = Phase::LeadIn;
	Mode m_mode = Mode::Square;
	float m_phaseStart = 0;

	// Test parameters
	float m_amplitude = 0;
	float m_periodS = 0;
	int m_periods = 0;

	float m_fuelMult = 1;

	Timer m_runTimer;
	float m_elapsedS = 0;

	int m_cylinderCount = 0;
	bool m_hasSensor[MAX_SENSORS];

	// Step 1
	static constexpr int STAIR_STEPS = 6;
	int m_stairStep = 0;
	float m_stairSum[STAIR_STEPS][MAX_SENSORS];
	uint32_t m_stairCount[STAIR_STEPS][MAX_SENSORS];

	// Step 2: injection and cut timing, written from the trigger callbacks
	volatile float m_lastInjectionS[MAX_CYLINDER_COUNT];
	volatile int m_pendingCut = -1;
	volatile bool m_cutDone = false;
	volatile float m_cutRefS = 0;

	int m_slot = -1;			// current cut slot; 0 only collects a baseline
	int m_mapSlots = 0;			// slots 1..m_mapSlots map cylinders to sensors
	int m_totalSlots = 0;		// all slots, known once the map is done
	int m_slotCylinder = -1;	// cylinder cut in the current slot
	bool m_slotCut = false;		// the current slot's cut happened
	bool m_slotUntimed = false; // the spark was skipped, but with no injection to time it from
	float m_slotRefS = 0;
	float m_slotArea[MAX_SENSORS];
	float m_baseSum[MAX_SENSORS];
	uint32_t m_baseCount[MAX_SENSORS];
	float m_baseline[MAX_SENSORS];
	uint32_t m_missedCuts = 0;

	float m_cutArea[MAX_CYLINDER_COUNT][MAX_SENSORS];
	uint8_t m_cutCount[MAX_CYLINDER_COUNT];

	uint16_t m_feedMask[MAX_SENSORS];
	uint16_t m_mainMask[MAX_SENSORS];
	bool m_useFixedMap = false;
	CylinderMap m_fixedMap;
	uint8_t m_shapeCylinders[MAX_CYLINDER_COUNT];
	int m_shapeCylinderCount = 0;
	float m_pathSum[MAX_SENSORS][CUT_BINS];
	uint16_t m_pathCuts[MAX_SENSORS];
	// The lean spike in m_pathSum: bins [start, end), set by the fit
	uint8_t m_spikeStart[MAX_SENSORS];
	uint8_t m_spikeEnd[MAX_SENSORS];

	// Step 3: tones, their amplitudes and phases, and the scale that sets the peak
	int m_nTones = 0;
	float m_freq[MAX_TONES];
	float m_toneAmp[MAX_TONES];
	float m_tonePhase[MAX_TONES];
	float m_toneScale = 0;

	// Per-tone quadrature accumulators for the known input u and each sensor's
	// lambda y.  H = Y/U gives the complex response per tone.
	float m_yc[MAX_SENSORS][MAX_TONES];
	float m_ys[MAX_SENSORS][MAX_TONES];
	float m_uc[MAX_TONES];
	float m_us[MAX_TONES];
	float m_toneLambdaSum[MAX_SENSORS];
	int m_tonePeriod = 0;
	float m_periodSum[MAX_SENSORS];
	uint32_t m_periodCount[MAX_SENSORS];
	uint32_t m_toneCount[MAX_SENSORS];

	// Diagnostics gathered during collection
	float m_rpmMin = 0;
	float m_rpmMax = 0;
	float m_rpmSum = 0;
	uint32_t m_rpmCount = 0;
	uint32_t m_badLambdaCount = 0;

	// Progress lines: rpm range since the last line, and the text buffer
	float m_winRpmMin = 0;
	float m_winRpmMax = 0;
	char m_line[96];

	// Fit: the next sensor; report: the next line
	int m_reportIndex = 0;
	static constexpr int REPORT_LINES_PER_CALLBACK = 8;

	bool m_hasResult = false;
	SensorResult m_result[MAX_SENSORS];
};
