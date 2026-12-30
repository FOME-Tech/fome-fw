#include "pch.h"

#include "fuel_math.h"
#include "fuel_schedule.h"
#include "init.h"
#include "manifold_model.h"
#include "map_predictor.h"
#include "speed_density_airmass.h"
#include "throttle_model.h"

using ::testing::_;

// ============================ Manifold model ============================

namespace {
// Flow through a nozzle as a fraction of its choked flow, from the textbook equation
double nozzleFlow(double pressureRatio) {
	constexpr double k = 1.4;
	double critical = pow(2 / (k + 1), k / (k - 1));
	auto flow = [](double pr) { return sqrt(std::max(0.0, pow(pr, 2 / k) - pow(pr, (k + 1) / k))); };
	return pressureRatio <= critical ? 1 : flow(std::min(pressureRatio, 1.0)) / flow(critical);
}

// The same physics as stepManifold, solved separately with tiny steps
double simulateManifold(double map, const ManifoldConditions& c, double seconds) {
	constexpr double dt = 20e-6;
	for (double t = 0; t < seconds - dt / 2; t += dt) {
		map += dt * (c.fillRate * nozzleFlow(map / c.inletPressure) - c.drawRate * map);
		map = std::min<double>(map, c.inletPressure);
	}
	return map;
}
} // namespace

TEST(ManifoldModel, MatchesSimulation) {
	// From nearly closed to a throttle much bigger than the engine needs
	for (float fillRate : {50, 200, 500, 1000, 5000}) {
		// The biggest throttle fills the manifold in only a few steps, so a step is a coarse way to follow it
		float tolerance = fillRate > 1000 ? 4 : 2.5;

		for (float start : {20, 50, 90}) {
			ManifoldConditions conditions{100, fillRate, 6};

			float map = start;
			for (int i = 0; i < 20; i++) {
				float expected = simulateManifold(start, conditions, 0.005 * i);
				EXPECT_NEAR(map, expected, tolerance) << "fill " << fillRate << " start " << start << " step " << i;
				map = stepManifold(map, conditions, 0.005);
			}
		}
	}
}

TEST(ManifoldModel, SettlesOnTheSameMapForAnyStep) {
	for (float fillRate : {0, 100, 400, 600, 2000, 20000}) {
		ManifoldConditions conditions{100, fillRate, 6};

		auto settle = [&](float start, float dt) {
			float map = start;
			for (int i = 0; i < 5000; i++) {
				map = stepManifold(map, conditions, dt);
			}
			return map;
		};

		float settled = settle(50, 0.005);
		EXPECT_NEAR(settle(100, 0.005), settled, 0.01) << fillRate;
		EXPECT_NEAR(settle(50, 0.001), settled, 0.05) << fillRate;
		EXPECT_NEAR(settle(50, 0.1), settled, 0.01) << fillRate;
		EXPECT_NEAR(simulateManifold(50, conditions, 3), settled, 1) << fillRate;
	}
}

TEST(ManifoldModel, WideOpenDoesntBounce) {
	// Far more throttle than engine, at a step much longer than the manifold takes to fill
	ManifoldConditions conditions{100, 20000, 6};

	float map = 30;
	for (int i = 0; i < 100; i++) {
		float next = stepManifold(map, conditions, 0.02);
		EXPECT_GE(next, map - 0.001f);
		EXPECT_LE(next, 100);
		map = next;
	}
	EXPECT_GT(map, 99);
}

TEST(ManifoldModel, NeverAboveInletPressure) {
	// Inlet pressure just dropped below MAP
	EXPECT_LE(stepManifold(150, {100, 1000, 6}, 0.005), 100);
	EXPECT_LE(stepManifold(100, {100, 1000, 0}, 0.005), 100);
}

// ============================ Prediction ============================

namespace {
constexpr float displacement = 2;
constexpr float tickSec = FAST_CALLBACK_PERIOD_MS / 1000.0f;
constexpr int tickMs = FAST_CALLBACK_PERIOD_MS;

class MapPrediction : public ::testing::Test {
protected:
	EngineTestHelper eth{engine_type_e::TEST_ENGINE};
	MapPredictor& dut = engine->module<MapPredictor>().unmock();
	MockVp3d unusedMapEstimate;
	SpeedDensityAirmass veModel{nullptr, unusedMapEstimate};

	// The simulated engine
	float realDiameter = 60;
	float realVolume = 6;
	float realVe = 80;
	float inletPressure = 101.325f;
	float rpm = 2000;
	float tps = 5;
	double realMap = 50;

	struct Tick {
		double time;
		float tps;
		float measured;
		float predicted;
		float error;
		double targetTime;
	};
	std::vector<Tick> ticks;
	// When step() moved the throttle
	double stepTime = 0;
	// Real MAP every 1 ms
	std::vector<double> realHistory;

	MapPrediction() {
		engineConfiguration->fuelAlgorithm = LM_SPEED_DENSITY;
		engineConfiguration->displacement = displacement;
		engineConfiguration->enableMapPrediction = true;
		engineConfiguration->throttleDiameter = realDiameter;
		engineConfiguration->manifoldVolume = 0;
		setTable(config->veTable, realVe);
		engine->engineState.sd.tChargeK = 273.15f + 40;
		engine->engineState.injectionOffset = 320;
		engine->engineState.injectionDuration = 5;
		Sensor::setMockValue(SensorType::Iat, 30);
		setRpm(rpm);
	}

	~MapPrediction() {
		// The averager outlives the test, and the clock starts again for the next one, so a reading left in it would
		// never time out
		getMapAvg(0).invalidate();
	}

	void setRpm(float newRpm) {
		rpm = newRpm;
		engine->rpmCalculator.setRpmValue(rpm);
	}

	// Real MAP some time ago
	double realMapAt(double time) const {
		double index = std::clamp<double>(time * 1000, 0, realHistory.size() - 1.0);
		size_t i = std::min<size_t>(index, realHistory.size() - 2);
		return realHistory[i] + (index - i) * (realHistory[i + 1] - realHistory[i]);
	}

	double now() const {
		return (realHistory.size() - 1) * 0.001;
	}

	void moveEngine(int milliseconds) {
		// The real engine doesn't use what's configured, only the shape of the throttle curve is shared
		auto configured = engineConfiguration->throttleDiameter;
		engineConfiguration->throttleDiameter = realDiameter;
		ManifoldConditions conditions;
		conditions.inletPressure = inletPressure;
		conditions.fillRate = engine->module<ThrottleModel>()->chokedFlow(tps, inletPressure, 30) * 0.28705f *
							  engine->engineState.sd.tChargeK / realVolume;
		conditions.drawRate = realVe / 100 * displacement / realVolume * rpm / 120;
		engineConfiguration->throttleDiameter = configured;

		for (int i = 0; i < milliseconds; i++) {
			if (realHistory.empty()) {
				realHistory.push_back(realMap);
			}
			realMap = simulateManifold(realMap, conditions, 0.001);
			realHistory.push_back(realMap);
			advanceTimeUs(1000);
		}
	}

	// Let the simulated engine settle, without the ECU looking
	void settle() {
		moveEngine(3000);
	}

	void updateEcu(float measured) {
		Sensor::setMockValue(SensorType::Map, measured);
		Sensor::setMockValue(SensorType::Tps1, tps);
		dut.update(rpm, veModel);
		ticks.push_back(
				{now(),
				 tps,
				 measured,
				 dut.predictedMap,
				 dut.mapPredictionError,
				 now() + (float)dut.mapPredictionLookAhead / (6 * rpm)});
	}

	void run(float seconds) {
		for (int i = 0; i < seconds / tickSec; i++) {
			moveEngine(tickMs);
			// The sensor lags by 3 ms
			updateEcu(realMapAt(now() - 0.003));
		}
	}

	struct Score {
		float withoutPrediction;
		float withPrediction;
		// Positive when it predicts too much
		float worstOver;
		float worstUnder;
	};

	// RMS error against what MAP really was at the end of each look-ahead. Leaves out ticks before the throttle moved,
	// as nothing can see that coming.
	Score score(double from) const {
		Score result{};
		int count = 0;
		for (const auto& tick : ticks) {
			if (tick.time <= from || tick.targetTime > now()) {
				continue;
			}
			float real = realMapAt(tick.targetTime);
			float error = tick.predicted - real;
			result.withoutPrediction += (tick.measured - real) * (tick.measured - real);
			result.withPrediction += error * error;
			result.worstOver = std::max(result.worstOver, error);
			result.worstUnder = std::max(result.worstUnder, -error);
			count++;
		}
		result.withoutPrediction = sqrtf(result.withoutPrediction / count);
		result.withPrediction = sqrtf(result.withPrediction / count);
		return result;
	}

	Score step(float fromTps, float toTps) {
		tps = fromTps;
		settle();
		run(1.5);
		tps = toTps;
		stepTime = now();
		run(0.5);
		return score(stepTime);
	}
};
} // namespace

TEST_F(MapPrediction, TipInMatchesRealManifold) {
	for (float speed : {1000, 2000, 4000, 7000}) {
		setRpm(speed);
		auto result = step(5, 15);
		EXPECT_GT(result.withoutPrediction, 1) << speed;
		EXPECT_LT(result.withPrediction, 0.1 * result.withoutPrediction) << speed;
		EXPECT_LT(result.worstOver, 1.5) << speed;
		EXPECT_LT(result.worstUnder, 1.5) << speed;
	}
}

TEST_F(MapPrediction, TipOutPredictsAFall) {
	auto result = step(20, 5);
	EXPECT_GT(result.withoutPrediction, 2);
	EXPECT_LT(result.withPrediction, 0.1 * result.withoutPrediction);

	// Just after the throttle closed, MAP hasn't moved yet
	tps = 20;
	settle();
	run(1.5);
	tps = 5;
	run(tickSec);
	EXPECT_LT(dut.predictedMap, ticks.back().measured - 3);
}

TEST_F(MapPrediction, WideOpenThrottle) {
	auto result = step(5, 100);
	EXPECT_LT(result.withPrediction, 0.15 * result.withoutPrediction);
	EXPECT_NEAR(dut.predictedMap, ticks.back().measured, 0.1);
}

TEST_F(MapPrediction, SteadyThrottleAddsNothing) {
	auto expectNothingAdded = [&](const char* what) {
		for (float position : {0, 2, 5, 10, 30, 100}) {
			for (float map : {25, 60, 100}) {
				tps = position;
				// The model hasn't converged until it's been running a while
				for (int i = 0; i < 1000; i++) {
					moveEngine(tickMs);
					updateEcu(map);
				}
				EXPECT_NEAR(dut.predictedMap, map, 0.1) << what << " tps " << position;
				EXPECT_NEAR(dut.mapPredictionError, 0, 0.1) << what << " tps " << position;
			}
		}
	};

	expectNothingAdded("correct");

	engineConfiguration->throttleDiameter = 2 * realDiameter;
	expectNothingAdded("diameter");
	engineConfiguration->throttleDiameter = realDiameter;

	engineConfiguration->manifoldVolume = 1;
	expectNothingAdded("volume");
	engineConfiguration->manifoldVolume = 0;

	setTable(config->veTable, 30);
	expectNothingAdded("VE");
}

TEST_F(MapPrediction, StillHelpsWithWrongSettings) {
	// 10% wrong diameter
	engineConfiguration->throttleDiameter = 1.1f * realDiameter;
	auto result = step(5, 15);
	EXPECT_LT(result.withPrediction, 0.6 * result.withoutPrediction);

	engineConfiguration->throttleDiameter = 0.9f * realDiameter;
	result = step(5, 15);
	EXPECT_LT(result.withPrediction, 0.6 * result.withoutPrediction);
	engineConfiguration->throttleDiameter = realDiameter;

	setTable(config->veTable, 0.8f * realVe);
	result = step(5, 15);
	EXPECT_LT(result.withPrediction, 0.4 * result.withoutPrediction);
}

TEST_F(MapPrediction, VolumeIsTheStrength) {
	// Prediction error is measured minus predicted, so it's negative when too much was predicted
	auto averageError = [&](float volume) {
		engineConfiguration->manifoldVolume = volume;
		ticks.clear();
		tps = 5;
		settle();
		run(1.5);
		tps = 15;
		size_t first = ticks.size();
		run(0.3);

		float sum = 0;
		for (size_t i = first; i < ticks.size(); i++) {
			sum += ticks[i].error;
		}
		return sum / (ticks.size() - first);
	};

	float correct = averageError(realVolume);
	// No volume set is the same as 3x displacement, which is what this engine has
	EXPECT_NEAR(averageError(0), correct, 0.01);
	EXPECT_LT(averageError(realVolume / 2), correct - 0.5);
	EXPECT_GT(averageError(realVolume * 2), correct + 0.5);
}

TEST_F(MapPrediction, ErrorChannelComparesTheSameMoment) {
	step(5, 15);

	// Nothing was predicted for the first look-ahead after the throttle moved. After that, the error should be tiny
	// even though MAP is still rising.
	double lookAhead = ticks.back().targetTime - ticks.back().time;
	float worstEarly = 0;
	float worstLate = 0;
	for (const auto& tick : ticks) {
		if (tick.time > stepTime && tick.time < stepTime + lookAhead) {
			worstEarly = std::max(worstEarly, fabsf(tick.error));
		} else if (tick.time > stepTime + lookAhead + 3 * tickSec) {
			worstLate = std::max(worstLate, fabsf(tick.error));
		}
	}

	EXPECT_GT(worstEarly, 2);
	EXPECT_LT(worstLate, 1);
}

TEST_F(MapPrediction, OldReadingsAreComparedWithTheModelThen) {
	// Like the real thing: MAP is averaged over a window for each cylinder, and held until the next one
	constexpr float kpaPerVolt = 40;
	engineConfiguration->map.sensor.type = MT_CUSTOM;
	engineConfiguration->map.sensor.hwChannel = EFI_ADC_4;
	engineConfiguration->mapLowValueVoltage = 0;
	engineConfiguration->map.sensor.lowValue = 0;
	engineConfiguration->mapHighValueVoltage = 5;
	engineConfiguration->map.sensor.highValue = 5 * kpaPerVolt;
	initMap();

	auto& averager = getMapAvg(0);

	setRpm(1000);

	// 180 degrees between windows is 30 ms, and a 48 degree window is 8 ms
	int msUntilWindow = 0;
	auto runWindowed = [&](float seconds) {
		for (int i = 0; i < seconds * 1000; i++) {
			if (msUntilWindow == 0) {
				averager.start(0);
				msUntilWindow = 30;
			}
			moveEngine(1);
			averager.submit(realMapAt(now() - 0.003) / kpaPerVolt);
			if (msUntilWindow == 30 - 7) {
				averager.stop();
			}
			msUntilWindow--;

			if (i % tickMs == 0) {
				updateEcu(averager.get().value_or(0));
			}
		}
	};

	tps = 5;
	settle();
	runWindowed(1.5);
	tps = 15;
	stepTime = now();
	runWindowed(0.5);

	auto result = score(stepTime);
	EXPECT_GT(result.withoutPrediction, 4);
	EXPECT_LT(result.withPrediction, 0.15 * result.withoutPrediction);

	// Middle of the window to its end, up to a whole period more, and the sensor's lag
	EXPECT_GE(dut.mapReadingAge, 4 + 3 - 1);
	EXPECT_LE(dut.mapReadingAge, 4 + 3 + 30 + 1);
}

TEST_F(MapPrediction, NeverAboveInletPressure) {
	// Without a sensor for it, inlet pressure is standard atmosphere, or baro
	engineConfiguration->manifoldVolume = 0.5;

	auto highestPrediction = [&](float map) {
		ticks.clear();
		tps = 5;
		for (int i = 0; i < 300; i++) {
			moveEngine(tickMs);
			updateEcu(map);
		}
		tps = 100;
		moveEngine(tickMs);
		updateEcu(map);
		return (float)dut.predictedMap;
	};

	EXPECT_NEAR(highestPrediction(80), 101.325f, 0.1);

	Sensor::setMockValue(SensorType::BarometricPressure, 85);
	EXPECT_NEAR(highestPrediction(80), 85, 0.1);

	// Boost, but nothing says what's upstream
	EXPECT_NEAR(highestPrediction(150), 150, 0.1);

	Sensor::setMockValue(SensorType::ThrottleInletPressure, 180);
	EXPECT_NEAR(highestPrediction(150), 180, 0.1);

	// Failed inlet sensor: back to baro
	Sensor::setInvalidMockValue(SensorType::ThrottleInletPressure);
	EXPECT_NEAR(highestPrediction(80), 85, 0.1);
}

TEST_F(MapPrediction, OnlyRunsWhenItCan) {
	auto isActive = [&] {
		run(0.1);
		// When it isn't active, nothing is left behind in the log
		EXPECT_EQ(dut.mapPredictionActive, dut.predictedMap > 0);
		return dut.mapPredictionActive;
	};

	settle();
	EXPECT_TRUE(isActive());

	engineConfiguration->enableMapPrediction = false;
	EXPECT_FALSE(isActive());
	engineConfiguration->enableMapPrediction = true;
	EXPECT_TRUE(isActive());

	engineConfiguration->fuelAlgorithm = LM_ALPHA_N;
	EXPECT_FALSE(isActive());
	engineConfiguration->fuelAlgorithm = LM_REAL_MAF;
	EXPECT_TRUE(isActive());

	// No diameter, and the default curve is empty
	engineConfiguration->throttleDiameter = 0;
	EXPECT_FALSE(isActive());
	setLinearCurve(config->throttleEstimateEffectiveAreaValues, 0, 500);
	EXPECT_TRUE(isActive());
	engineConfiguration->throttleDiameter = realDiameter;

	// The simulated engine needs a charge temperature too, so only hide it from the ECU
	moveEngine(tickMs);
	engine->engineState.sd.tChargeK = NAN;
	dut.update(rpm, veModel);
	EXPECT_FALSE(dut.mapPredictionActive);
	engine->engineState.sd.tChargeK = 300;
	EXPECT_TRUE(isActive());

	moveEngine(tickMs);
	Sensor::setInvalidMockValue(SensorType::Tps1);
	dut.update(rpm, veModel);
	EXPECT_FALSE(dut.mapPredictionActive);
	EXPECT_TRUE(isActive());

	moveEngine(tickMs);
	Sensor::setInvalidMockValue(SensorType::Map);
	dut.update(rpm, veModel);
	EXPECT_FALSE(dut.mapPredictionActive);
	EXPECT_TRUE(isActive());
}

TEST_F(MapPrediction, StartsFromMeasuredMap) {
	// Cranking: MAP is falling, and the model stays out of it
	engine->rpmCalculator.setRpmValue(0);
	engine->rpmCalculator.setRpmValue(200);
	ASSERT_TRUE(engine->rpmCalculator.isCranking());
	rpm = 200;
	moveEngine(tickMs);
	updateEcu(95);
	EXPECT_FALSE(dut.mapPredictionActive);

	// First update once it's running
	setRpm(1000);
	moveEngine(tickMs);
	updateEcu(70);
	EXPECT_TRUE(dut.mapPredictionActive);
	EXPECT_NEAR(dut.modelMap, 70, 0.1);

	// It's the same after a gap in updates
	run(1);
	moveEngine(500);
	updateEcu(42);
	EXPECT_NEAR(dut.modelMap, 42, 0.1);
}

TEST_F(MapPrediction, LookAheadAngle) {
	setRpm(1000);
	engine->engineState.injectionDuration = 10; // 60 degrees

	// A calculation is 2 ms old on average, 12 degrees
	auto lookAhead = [&](InjectionTimingMode mode, float phase) {
		engineConfiguration->injectionTimingMode = mode;
		engine->engineState.injectionOffset = phase;
		return MapPredictor::getLookAheadAngle(rpm);
	};

	// The intake valve closes 50 degrees after BDC, 590 after the firing TDC
	EXPECT_NEAR(lookAhead(InjectionTimingMode::End, 320), 12 + 60 + 270, 0.1);
	EXPECT_NEAR(lookAhead(InjectionTimingMode::Center, 320), 12 + 30 + 270, 0.1);
	EXPECT_NEAR(lookAhead(InjectionTimingMode::Start, 320), 12 + 270, 0.1);

	// Finishing after the valve closes is fuel for the next cycle
	EXPECT_NEAR(lookAhead(InjectionTimingMode::End, 589), 12 + 60 + 1, 0.1);
	EXPECT_NEAR(lookAhead(InjectionTimingMode::End, 600), 12 + 60 + 710, 0.1);
}

TEST_F(MapPrediction, DoesntChangeFueling) {
	setCylinderCount(4);
	engineConfiguration->globalFuelCorrection = 1;

	auto tipIn = [&](bool enable) {
		engineConfiguration->enableMapPrediction = enable;

		std::vector<float> results;
		for (int i = 0; i < 100; i++) {
			advanceTimeUs(5000);
			Sensor::setMockValue(SensorType::Tps1, i < 50 ? 5 : 40);
			Sensor::setMockValue(SensorType::Map, i < 50 ? 40 : 40 + i - 50);
			results.push_back(getCycleInjectionMass(rpm, false));
			results.push_back(engine->engineState.ignitionLoad);
			results.push_back(engine->fuelComputer.sdAirMassInOneCylinder);
			results.push_back(engine->engineState.currentVe);
			results.push_back(engine->engineState.veTableYAxis);
		}
		return results;
	};

	// So that a VE from the wrong MAP would show
	setLinearCurve(config->veLoadBins, 10, 100);
	for (size_t i = 0; i < efi::size(config->veTable); i++) {
		for (size_t j = 0; j < efi::size(config->veTable[0]); j++) {
			config->veTable[i][j] = 50 + 2 * i;
		}
	}

	auto without = tipIn(false);
	EXPECT_FALSE(dut.mapPredictionActive);
	auto with = tipIn(true);
	EXPECT_TRUE(dut.mapPredictionActive);

	EXPECT_GT(without[0], 0);
	EXPECT_EQ(without, with);
}
