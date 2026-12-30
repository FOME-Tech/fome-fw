/**
 * @file test_trigger_emulator.cpp
 *
 * The trigger stimulator ("self stimulation"), which plays the configured trigger pattern in to the decoder.
 *
 * Tests named DISABLED_ reproduce known firmware bugs. They are written to pass once the bug is fixed:
 * enable them as part of the fix. Run them today with --gtest_also_run_disabled_tests.
 */

#include "pch.h"

#include "tooth_logger.h"
#include "trigger_emulator_algo.h"

namespace {

class TriggerEmulator : public ::testing::Test {
protected:
	TriggerEmulator()
		: eth(engine_type_e::TEST_ENGINE) {
		// The tooth log, which these tests read, stops above this
		engineConfiguration->engineSnifferRpmThreshold = 20'000;
		// Only the trigger matters here
		engineConfiguration->isInjectionEnabled = false;
		engineConfiguration->isIgnitionEnabled = false;
		// One pattern per crank revolution
		engineConfiguration->skippedWheelOnCam = false;
		setToothedWheel(36, 1);
		engine->periodicSlowCallback();
		eth.moveTimeForwardUs(US_PER_SECOND);
	}

	~TriggerEmulator() {
		// The stimulator is static: don't leave it running for the next test
		disableTriggerStimulator();
	}

	void setToothedWheel(int total, int skipped) {
		engineConfiguration->trigger.customTotalToothCount = total;
		engineConfiguration->trigger.customSkippedToothCount = skipped;
		eth.setTriggerType(trigger_type_e::TT_TOOTHED_WHEEL);
	}

	void start(int rpm) {
		enableTriggerStimulator();
		setTriggerEmulatorRPM(rpm);
	}

	void run(int ms) {
		for (int i = 0; i < ms; i += 5) {
			eth.moveTimeForwardAndInvokeEventsUs(5000);
			engine->periodicFastCallback();
			if (i % 50 == 0) {
				engine->periodicSlowCallback();
			}
		}
	}

	static float rpm() {
		return Sensor::getOrZero(SensorType::Rpm);
	}

	static bool synced() {
		return engine->triggerCentral.triggerState.getShaftSynchronized();
	}

	static uint32_t errors() {
		return engine->triggerCentral.triggerState.triggerErrorCounter;
	}

	// Times in us of the rising edges the decoder was given since the log was last cleared
	static std::vector<uint32_t> rises() {
		std::vector<uint32_t> result;
		bool last = true;
		for (const auto& e : getCompositeEvents()) {
			if (e.primaryTrigger && !last) {
				result.push_back(e.timestamp / US_TO_NT_MULTIPLIER);
			}
			last = e.primaryTrigger;
		}
		return result;
	}

	EngineTestHelper eth;
};

} // namespace

// Every tooth is where the pattern says it is, including after many revolutions
TEST_F(TriggerEmulator, PlaysThePattern) {
	start(1000);
	run(2000);
	EnableToothLogger(); // clears it
	run(10'000);

	auto teeth = rises();
	// 166.7 revolutions of 35 teeth
	ASSERT_NEAR(teeth.size(), 5833, 3);

	// 60 ms per revolution, 1.667 ms per tooth
	constexpr float tooth = 60'000.0f / 36;
	int gaps = 0;
	for (size_t i = 1; i < teeth.size(); i++) {
		float delta = teeth[i] - teeth[i - 1];
		if (delta > 1.5f * tooth) {
			ASSERT_NEAR(delta, 2 * tooth, 10) << i;
			gaps++;
		} else {
			ASSERT_NEAR(delta, tooth, 10) << i;
		}
	}
	EXPECT_NEAR(gaps, 167, 1);
	EXPECT_NEAR(teeth.back() - teeth.front(), 10e6, 2 * tooth);

	EXPECT_NEAR(rpm(), 1000, 5);
	EXPECT_TRUE(synced());
	EXPECT_EQ(errors(), 0u);
}

TEST_F(TriggerEmulator, FollowsRpm) {
	start(500);
	for (int target : {500, 3000, 1000, 8000, 200, 2000}) {
		SCOPED_TRACE(target);
		setTriggerEmulatorRPM(target);
		run(2000);
		EXPECT_NEAR(rpm(), target, target * 0.01f);
		EXPECT_TRUE(synced());
	}
}

TEST_F(TriggerEmulator, StopAndRestart) {
	for (int i = 0; i < 5; i++) {
		SCOPED_TRACE(i);
		start(1500);
		run(1000);
		EXPECT_NEAR(rpm(), 1500, 15);

		disableTriggerStimulator();
		run(100);
		EnableToothLogger();
		run(5000);
		EXPECT_EQ(getCompositeEvents().size(), 0u);
		EXPECT_EQ(rpm(), 0);
	}
}

// Enabling it when it's already running does nothing
TEST_F(TriggerEmulator, StartTwice) {
	start(1500);
	run(1000);
	enableTriggerStimulator();
	run(1000);
	EXPECT_NEAR(rpm(), 1500, 15);
	EXPECT_EQ(errors(), 0u);
}

TEST_F(TriggerEmulator, RecoversFromStall) {
	start(1000);
	run(1000);

	for (int stallUs : {3000, 200'000, 3'000'000}) {
		SCOPED_TRACE(stallUs);
		eth.moveTimeForwardUs(stallUs);
		run(2000);
		EXPECT_NEAR(rpm(), 1000, 10);
		EXPECT_TRUE(synced());
	}
}

// Two channels
TEST_F(TriggerEmulator, SecondaryTrigger) {
	eth.setTriggerType(trigger_type_e::TT_MAZDA_MIATA_NA);
	start(1000);
	run(5000);
	EXPECT_NEAR(rpm(), 1000, 10);
	EXPECT_TRUE(synced());
	EXPECT_EQ(errors(), 0u);
}

// The pattern changes underneath it, at various points in the revolution
TEST_F(TriggerEmulator, TriggerChangeWhileRunning) {
	setToothedWheel(12, 1);

	for (int offsetMs : {0, 15, 35, 55}) {
		SCOPED_TRACE(offsetMs);
		start(1000);
		run(1000 + offsetMs);

		// Longer
		setToothedWheel(60, 2);
		run(3000);
		EXPECT_NEAR(rpm(), 1000, 10);
		EXPECT_TRUE(synced());

		// Shorter
		run(offsetMs);
		setToothedWheel(12, 1);
		run(3000);
		EXPECT_NEAR(rpm(), 1000, 10);
		EXPECT_TRUE(synced());

		disableTriggerStimulator();
		run(3000);
	}
}

// As above, but at a speed where a revolution takes less time than it's allowed to fall behind. It walks off the end of
// the new pattern through whatever the old one left behind, and then off the end of the array: a critical error.
TEST_F(TriggerEmulator, DISABLED_ShorterTriggerAtHighRpm) {
	for (int offsetUs : {1000, 3000, 5000}) {
		SCOPED_TRACE(offsetUs);
		setToothedWheel(60, 2);
		start(8000);
		run(1000);
		eth.moveTimeForwardAndInvokeEventsUs(offsetUs);

		ASSERT_NO_THROW({
			setToothedWheel(12, 1);
			run(2000);
		});
		EXPECT_NEAR(rpm(), 8000, 80);

		disableTriggerStimulator();
		run(3000);
	}
}

// 0 RPM is paused. It starts again when it gets a speed.
TEST_F(TriggerEmulator, ResumesFromZeroRpm) {
	start(1000);
	run(1000);
	setTriggerEmulatorRPM(0);
	run(5000);
	setTriggerEmulatorRPM(1000);
	run(2000);
	EXPECT_NEAR(rpm(), 1000, 10);
	EXPECT_TRUE(synced());
}

// While paused, it plays the pattern's first edge again every 100 ms
TEST_F(TriggerEmulator, DISABLED_ZeroRpmIsSilent) {
	start(1000);
	run(1000);
	setTriggerEmulatorRPM(0);
	run(1000);

	EnableToothLogger();
	run(5000);
	EXPECT_EQ(getCompositeEvents().size(), 0u);
	EXPECT_EQ(rpm(), 0);
}
