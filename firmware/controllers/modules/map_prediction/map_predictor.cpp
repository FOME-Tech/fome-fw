/**
 * @file map_predictor.cpp
 */

#include "pch.h"

#include "map_predictor.h"
#include "manifold_model.h"
#include "airmass.h"
#include "speed_density_base.h"
#include "fuel_schedule.h"

// Where the intake valve closes, after its BDC. Not a setting: being 50 degrees out hardly matters, but nothing would
// show the user that it's wrong.
static constexpr angle_t intakeCloseAfterBdc = 50;

// The sensor and its input filter lag the real pressure by about this much
static constexpr float mapSensorLagMs = 3;

static constexpr float defaultVolumePerDisplacement = 3;

// The model's steps are always stable, so this is only about accuracy. Each one costs a VE lookup, and replaying real
// driving with 8 steps is no better than with 4.
static constexpr int lookAheadSteps = 4;

// If updates stopped for longer than this, start again instead of catching up
static constexpr float maxStepSec = 0.1f;

// Never predict an unrealistically deep vacuum, unless that's what was measured
static constexpr float minPredictedMap = 10;

// Is time a at or after time b?
static bool isAtOrAfter(uint32_t a, uint32_t b) {
	return static_cast<int32_t>(a - b) >= 0;
}

struct MapReading {
	float map;
	// When the manifold was at that pressure
	efitick_t time;
};

static expected<MapReading> getMapReading(efitick_t nowNt) {
	// The reading and its time have to belong together, and a new one can arrive from an interrupt
	chibios_rt::CriticalSectionLocker csl;

	auto map = Sensor::get(SensorType::Map);
	if (!map) {
		return unexpected;
	}

	// Without a value from the sampling windows, MAP comes from the slow ADC, which is always recent
	bool isWindowed = Sensor::get(SensorType::MapFast).Valid;
	efitick_t sampleTime = isWindowed ? getMapAvg(0).getSampleTime() : nowNt;

	return MapReading{map.Value, sampleTime - MS2NT(mapSensorLagMs)};
}

static float getInletPressure(float measuredMap) {
	float inletPressure = Sensor::get(SensorType::ThrottleInletPressure)
								  .value_or(Sensor::get(SensorType::BarometricPressure).value_or(101.325f));

	// The throttle can't raise pressure. In boost without an inlet pressure sensor, this leaves nothing to predict.
	return std::max(inletPressure, measuredMap);
}

/*static*/ angle_t MapPredictor::getLookAheadAngle(float rpm) {
	const auto& state = engine->engineState;

	// After the cylinder's firing TDC, which is also what the injection phase is relative to
	angle_t intakeBdc = engineConfiguration->twoStroke ? 180 : 540;

	angle_t phaseToClose = intakeBdc + intakeCloseAfterBdc - state.injectionOffset;
	if (phaseToClose < 0) {
		// Too late for this intake stroke, so the fuel is for the next one
		phaseToClose += state.engineCycle;
	}

	// The pulse width has to be decided before the injector opens. In batch mode this is the second of a cylinder's two
	// pulses: the first is a revolution earlier, but predicting too little is safer than too much.
	angle_t openToPhase = getInjectionAngleCorrection(state.injectionDuration, getOneDegreeTimeUs(rpm));

	// A calculation is used until the next one, so on average it's half a period old
	angle_t calculationAge = 0.5f * FAST_CALLBACK_PERIOD_MS / getOneDegreeTimeMs(rpm);

	return calculationAge + openToPhase + phaseToClose;
}

void MapPredictor::reset() {
	m_historyCount = 0;

	mapPredictionActive = false;
	predictedMap = 0;
	modelMap = 0;
	mapPredictionError = 0;
	mapPredictionLookAhead = 0;
	mapReadingAge = 0;
}

void MapPredictor::update(float rpm, const AirmassVeModelBase& veModel) {
	ScopePerf perf(PE::PredictMap);

	efitick_t nowNt = getTimeNowNt();

	auto reading = getMapReading(nowNt);
	auto tps = Sensor::get(SensorType::Tps1);
	float chargeTemp = engine->engineState.sd.tChargeK;

	// Alpha-N airmass already follows the throttle, and its VE table isn't one that this model can use
	bool canPredict = engineConfiguration->enableMapPrediction && engineConfiguration->fuelAlgorithm != LM_ALPHA_N &&
					  engine->rpmCalculator.isRunning() && rpm > 0 && reading && tps && chargeTemp > 0;
	if (!canPredict) {
		reset();
		return;
	}

	float measuredMap = reading.Value.map;
	uint32_t measuredTime = static_cast<uint32_t>(reading.Value.time);

	float inletPressure = getInletPressure(measuredMap);
	float chokedFlow = engine->module<ThrottleModel>()->chokedFlow(
			tps.Value, inletPressure, Sensor::get(SensorType::Iat).value_or(20));

	float volume = engineConfiguration->manifoldVolume;
	if (volume <= 0) {
		volume = defaultVolumePerDisplacement * engineConfiguration->displacement;
	}

	if (volume <= 0 || engine->module<ThrottleModel>()->chokedFlow(100, inletPressure, 20) <= 0) {
		// No throttle diameter, and the curve is empty
		reset();
		return;
	}

	ManifoldConditions conditions;
	conditions.inletPressure = inletPressure;
	conditions.fillRate = chokedFlow / idealGasLaw(volume, 1, chargeTemp);

	// The engine displaces this many manifold volumes per second
	float cyclesPerSecond = rpm / (engineConfiguration->twoStroke ? 60 : 120);
	float displacedPerSecond = cyclesPerSecond * engineConfiguration->displacement / volume;

	auto step = [&](float map, float dt) {
		// Don't publish state: this isn't the VE that fueling uses
		float ve = veModel.getVe(rpm, map, false, VeTableType::SpeedDensity);
		conditions.drawRate = std::max(ve, 0.0f) * displacedPerSecond;
		return stepManifold(map, conditions, dt);
	};

	// Move the model up to now
	float dt = NT2USF(nowNt - m_lastUpdate) * 1e-6f;
	if (m_historyCount == 0 || dt > maxStepSec) {
		reset();
		m_modelMap = measuredMap;
	} else if (dt > 0) {
		m_modelMap = step(m_modelMap, dt);
	} else {
		return;
	}
	m_lastUpdate = nowNt;

	// Before adding this update to the history, which doesn't have a prediction yet
	checkPrediction(measuredMap, measuredTime);

	uint32_t now = static_cast<uint32_t>(nowNt);
	auto& entry = pushHistory(now, m_modelMap);

	// What the model said when the MAP reading was taken
	float modelAtReading = interpolateHistory(&HistoryEntry::time, &HistoryEntry::modelMap, measuredTime)
								   .value_or(getHistory(m_historyCount - 1).modelMap);

	// Hold the throttle where it is, and see where the model will be when the intake valve closes
	angle_t lookAheadAngle = getLookAheadAngle(rpm);
	float lookAheadSec = lookAheadAngle * getOneDegreeTimeUs(rpm) * 1e-6f;
	float modelAtClose = m_modelMap;
	for (int i = 0; i < lookAheadSteps; i++) {
		modelAtClose = step(modelAtClose, lookAheadSec / lookAheadSteps);
	}

	// Measured MAP is never above inlet pressure, see getInletPressure()
	entry.predictedMap = std::clamp<float>(
			measuredMap + (modelAtClose - modelAtReading), std::min(minPredictedMap, measuredMap), inletPressure);
	entry.targetTime = now + static_cast<uint32_t>(USF2NT(lookAheadSec * 1e6f));

	mapPredictionActive = true;
	predictedMap = entry.predictedMap;
	modelMap = m_modelMap;
	mapPredictionLookAhead = lookAheadAngle;
	mapReadingAge = NT2USF(nowNt - reading.Value.time) * 1e-3f;
}

// Compare a new MAP reading with what was predicted for that moment
void MapPredictor::checkPrediction(float measuredMap, uint32_t measuredTime) {
	if (m_historyCount == 0 || measuredTime == m_lastCheckedTime) {
		return;
	}

	m_lastCheckedTime = measuredTime;

	if (auto predicted = interpolateHistory(&HistoryEntry::targetTime, &HistoryEntry::predictedMap, measuredTime)) {
		mapPredictionError = measuredMap - predicted.Value;
	}
}

const MapPredictor::HistoryEntry& MapPredictor::getHistory(size_t age) const {
	return m_history[(m_newest + historyLength - age) % historyLength];
}

MapPredictor::HistoryEntry& MapPredictor::pushHistory(uint32_t time, float map) {
	m_newest = (m_newest + 1) % historyLength;
	m_historyCount = std::min(m_historyCount + 1, historyLength);

	auto& entry = m_history[m_newest];
	entry.time = time;
	entry.modelMap = map;
	return entry;
}

expected<float> MapPredictor::interpolateHistory(
		uint32_t HistoryEntry::* timeField, float HistoryEntry::* valueField, uint32_t time) const {
	for (size_t age = 0; age < m_historyCount; age++) {
		const auto& before = getHistory(age);

		if (!isAtOrAfter(time, before.*timeField)) {
			continue;
		}

		if (age == 0) {
			// Newer than everything
			return before.*valueField;
		}

		const auto& after = getHistory(age - 1);
		float span = static_cast<float>(after.*timeField - before.*timeField);
		float fraction = static_cast<float>(time - before.*timeField) / span;
		return before.*valueField + fraction * (after.*valueField - before.*valueField);
	}

	return unexpected;
}
