/**
 * @file test_soft_spark_limiter.cpp
 *
 * The limiter that cuts a fraction of sparks, on its own and at the coils of a simulated engine.
 */

#include "pch.h"

#include "soft_spark_limiter.h"

#include "harness/engine_invariants.h"

TEST(SoftSparkLimiter, DeliversRequestedRatio) {
	for (float ratio : {0.01f, 0.1f, 0.25f, 0.33f, 0.5f, 0.6f, 0.75f, 0.9f, 0.99f}) {
		SoftSparkLimiter dut;
		dut.setTargetSkipRatio(ratio);

		int skips = 0;

		// Never more than one spark away from the target, not just right on average
		for (int sparks = 1; sparks <= 5000; sparks++) {
			skips += dut.shouldSkip();
			ASSERT_NEAR(ratio * sparks, skips, 1.01f) << "ratio " << ratio << " after " << sparks << " sparks";
		}
	}
}

TEST(SoftSparkLimiter, NoCutAndFullCutAreExact) {
	SoftSparkLimiter dut;

	// Off until told otherwise
	EXPECT_FALSE(dut.shouldSkip());

	// Coming from a partial cut there's usually some owed. That mustn't cost a spark after the cut
	// ends, or let one through after a full cut starts.
	for (int i = 0; i < 1000; i++) {
		dut.setTargetSkipRatio(0.5f);
		dut.shouldSkip();
		dut.setTargetSkipRatio(0);
		ASSERT_FALSE(dut.shouldSkip());

		dut.setTargetSkipRatio(0.5f);
		dut.shouldSkip();
		dut.setTargetSkipRatio(1);
		ASSERT_TRUE(dut.shouldSkip());
		ASSERT_TRUE(dut.shouldSkip());
	}
}

TEST(SoftSparkLimiter, OutOfRangeRatio) {
	SoftSparkLimiter dut;

	for (int i = 0; i < 100; i++) {
		dut.setTargetSkipRatio(-0.5f);
		ASSERT_FALSE(dut.shouldSkip());

		dut.setTargetSkipRatio(NAN);
		ASSERT_FALSE(dut.shouldSkip());

		dut.setTargetSkipRatio(2);
		ASSERT_TRUE(dut.shouldSkip());
	}
}

// The cut must not settle on the same cylinders, even at ratios that divide evenly in to the
// cylinder count
TEST(SoftSparkLimiter, SharesCutBetweenCylinders) {
	for (int cylinders : {3, 4, 6, 8}) {
		for (float ratio : {0.25f, 0.5f, 0.75f}) {
			SoftSparkLimiter dut;
			dut.setTargetSkipRatio(ratio);

			const int cycles = 10000;
			std::vector<int> skips(cylinders);

			for (int cycle = 0; cycle < cycles; cycle++) {
				for (int cyl = 0; cyl < cylinders; cyl++) {
					skips[cyl] += dut.shouldSkip();
				}
			}

			for (int cyl = 0; cyl < cylinders; cyl++) {
				EXPECT_NEAR(ratio, (float)skips[cyl] / cycles, 0.03f)
						<< "cylinder " << cyl << " of " << cylinders << ", ratio " << ratio;
			}
		}
	}
}

namespace {

void setupSparkCutEngine(EngineTestHelper& eth) {
	setCrankOperationMode();
	setupSimpleTestEngineWithMaf(&eth, IM_SEQUENTIAL, trigger_type_e::TT_TOOTHED_WHEEL_36_2);
	engineConfiguration->ignitionMode = IM_WASTED_SPARK;
	engineConfiguration->isIgnitionEnabled = true;
	engineConfiguration->isInjectionEnabled = false;
}

// Fraction of its sparks the engine fires over the next 100 cycles
float measureFiredRatio(EngineSim& sim, const OutputRecorder& recorder) {
	// Let the last change take effect
	sim.runCycles(2);

	auto from = sim.nowUs();
	const int cycles = 100;
	sim.runCycles(cycles);

	size_t sparks = 0;
	for (const auto& pulse : recorder.pulses(OutputKind::Coil)) {
		if (pulse.startUs >= from) {
			sparks++;
		}
	}

	// Four cylinders, wasted spark: every coil fires twice per cycle
	return (float)sparks / (4 * 2 * cycles);
}

} // namespace

TEST(SoftSparkLimiter, TorqueReductionCutsRequestedSparks) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setupSparkCutEngine(eth);

	// Retard covers requests up to 0.5, and cut the rest
	setLinearCurve(config->torqueReductionRetardReqBins, 0, 0.5, 0.01);
	setArrayValues(config->torqueReductionRetard, 0);

	OutputRecorder recorder;
	EngineSim sim(eth, &recorder);
	sim.setRpm(3000);
	sim.runCycles(10);

	auto& controller = engine->torqueReductionController;

	controller.setReductionRequest(0.5f);
	EXPECT_NEAR(1, measureFiredRatio(sim, recorder), 0.005f);

	controller.setReductionRequest(0.75f);
	EXPECT_NEAR(0.5f, measureFiredRatio(sim, recorder), 0.01f);

	// Eliminate torque: every spark is cut
	controller.setReductionRequest(1);
	EXPECT_EQ(0, measureFiredRatio(sim, recorder));

	// ...and they all come back
	controller.setReductionRequest(0);
	EXPECT_NEAR(1, measureFiredRatio(sim, recorder), 0.005f);
}

// The antilag spark skip setting must do nothing unless antilag is active
TEST(SoftSparkLimiter, AntilagSkipsOnlyWhileActive) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setupSparkCutEngine(eth);

	// The most TunerStudio allows
	engineConfiguration->ALSSkipRatio = 2;
	engineConfiguration->antiLagActivationMode = ALWAYS_ON_ANTILAG;
	engineConfiguration->antiLagEnabled = false;

	engineConfiguration->ALSMinRPM = 1000;
	engineConfiguration->ALSMaxRPM = 4000;
	engineConfiguration->ALSMinCLT = 0;
	engineConfiguration->ALSMaxCLT = 105;
	engineConfiguration->ALSMaxTPS = 5;
	Sensor::setMockValue(SensorType::Clt, 70);
	Sensor::setMockValue(SensorType::DriverThrottleIntent, 0);

	OutputRecorder recorder;
	EngineSim sim(eth, &recorder);
	sim.setRpm(3000);
	sim.runCycles(10);

	EXPECT_NEAR(1, measureFiredRatio(sim, recorder), 0.005f);

	engineConfiguration->antiLagEnabled = true;
	EXPECT_EQ(0, measureFiredRatio(sim, recorder));

	// Must come back once it's over, even from a full cut
	engineConfiguration->antiLagEnabled = false;
	EXPECT_NEAR(1, measureFiredRatio(sim, recorder), 0.005f);
}
