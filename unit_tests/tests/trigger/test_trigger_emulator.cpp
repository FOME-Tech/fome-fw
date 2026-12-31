/**
 * @file test_trigger_emulator.cpp
 *
 * The trigger stimulator, which plays the configured trigger pattern in to the decoder ("self stimulation"), or on
 * output pins.
 */

#include "pch.h"

#include "harness/late_scheduler.h"
#include "tooth_logger.h"
#include "trigger_emulator_algo.h"

#include <random>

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
		engine->scheduler.setMockExecutor(&scheduler);
	}

	~TriggerEmulator() {
		// The stimulator is static: don't leave it running for the next test
		disableTriggerStimulator();
		engine->scheduler.setMockExecutor(nullptr);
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
			runEvents(5000);
			engine->periodicFastCallback();
			if (i % 50 == 0) {
				engine->periodicSlowCallback();
			}
		}
	}

	// Only the stimulator, without the engine's periodic callbacks
	void runEvents(int us) {
		scheduler.runUntil(getTimeNowUs() + us);
	}

	// The CPU stops: time passes, but nothing runs
	static void stall(int us) {
		setTimeNowUs(getTimeNowUs() + us);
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
	LateScheduler scheduler;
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
	std::vector<uint32_t> gapEnds;
	for (size_t i = 1; i < teeth.size(); i++) {
		float delta = teeth[i] - teeth[i - 1];
		if (delta > 1.5f * tooth) {
			ASSERT_NEAR(delta, 2 * tooth, 10) << i;
			gapEnds.push_back(teeth[i]);
		} else {
			ASSERT_NEAR(delta, tooth, 10) << i;
		}
	}
	EXPECT_NEAR(gapEnds.size(), 167, 1);
	// The speed is right over all of it, not only from one tooth to the next
	ASSERT_GE(gapEnds.size(), 2u);
	EXPECT_NEAR(gapEnds.back() - gapEnds.front(), (gapEnds.size() - 1) * 60'000.0, 20);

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

// The interrupt for a tooth runs late when the ECU is busy with something else. The decoder is told when the tooth was
// due, not when it ran, so it sees a perfect wheel however busy it is.
TEST_F(TriggerEmulator, LateInterruptsDoNotMoveTeeth) {
	setToothedWheel(60, 2);

	// 6000 divides in to whole ticks per revolution, 7000 doesn't
	for (int speed : {6000, 7000}) {
		// Less than the time between teeth, and then enough for several to be overdue at once
		for (int maxLateUs : {100, 700}) {
			SCOPED_TRACE(testing::Message() << speed << " rpm, up to " << maxLateUs << " us late");
			start(speed);
			run(1000);
			ASSERT_TRUE(synced());
			uint32_t errorsBefore = errors();
			EnableToothLogger();

			int64_t begin = getTimeNowUs();
			std::mt19937 rng(speed + maxLateUs);
			for (int i = 0; i < 20'000; i++) {
				scheduler.latencyUs = rng() % maxLateUs;
				runEvents(50);
				if (i % 100 == 0) {
					engine->periodicFastCallback();
					ASSERT_NEAR(rpm(), speed, speed * 0.001f);
				}
			}
			scheduler.latencyUs = 0;

			EXPECT_EQ(errors(), errorsBefore);
			EXPECT_TRUE(synced());

			// Rising edges, in ticks
			std::vector<uint32_t> teeth;
			bool last = true;
			for (const auto& e : getCompositeEvents()) {
				if (e.primaryTrigger && !last) {
					teeth.push_back(e.timestamp);
				}
				last = e.primaryTrigger;
			}
			// None missing
			ASSERT_NEAR(teeth.size(), (getTimeNowUs() - begin) * 1e-6 * speed / 60 * 58, 10);

			double tooth = 60.0 * US2NT(US_PER_SECOND_LL) / speed / 60;
			for (size_t i = 1; i < teeth.size(); i++) {
				uint32_t gap = teeth[i] - teeth[i - 1];
				ASSERT_NEAR(gap, gap > 1.5 * tooth ? 3 * tooth : tooth, 1.01) << "tooth " << i;
			}

			disableTriggerStimulator();
			run(3000);
		}
	}
}

// An F4 or F7 stops for a second or two to write flash when a tune is burned. Afterwards the pattern carries on from
// the tooth where it stopped, so there's one long gap and nothing else out of place.
TEST_F(TriggerEmulator, CarriesOnAfterStall) {
	start(1000);
	run(1000);

	for (int stallUs : {200'000, 1'900'000}) {
		for (int offsetUs = 0; offsetUs < 60'000; offsetUs += 7300) {
			SCOPED_TRACE(testing::Message() << "stalled " << stallUs << " at " << offsetUs);
			run(1000);
			EnableToothLogger();
			run(200);
			runEvents(offsetUs);
			stall(stallUs);
			run(500);

			// 35 teeth between the wheel's gaps every time, across the stall too
			auto teeth = rises();
			int sinceGap = -1;
			int stalls = 0;
			int gaps = 0;
			for (size_t i = 1; i < teeth.size(); i++) {
				float delta = (teeth[i] - teeth[i - 1]) / (60'000.0f / 36);
				bool isStall = delta > 3;
				stalls += isStall;
				if (!isStall) {
					ASSERT_NEAR(delta, std::round(delta), 0.02f) << i;
					ASSERT_LE(delta, 2.1f) << i;
				}

				// The stall can also land in the gap
				if (delta > 1.5f && (!isStall || sinceGap == 35)) {
					ASSERT_TRUE(sinceGap == -1 || sinceGap == 35) << sinceGap << " teeth between gaps";
					sinceGap = 0;
					gaps++;
				}
				sinceGap += sinceGap >= 0;
			}

			EXPECT_EQ(stalls, 1);
			EXPECT_GE(gaps, 11);
			EXPECT_NEAR(rpm(), 1000, 10);
			EXPECT_TRUE(synced());
		}
	}
}

// With a single tooth, speed is measured over a whole engine cycle, so it's wrong for the one with the stall in it. Any
// longer keeps outputs that need a running engine switched off. Hardware CI uses this trigger, and sees that after
// every burn.
TEST_F(TriggerEmulator, SpeedAfterStallWithOneTooth) {
	eth.setTriggerType(trigger_type_e::TT_ONE);
	start(1000);

	for (int stallUs : {500'000, 1'900'000}) {
		for (int offsetUs = 0; offsetUs < 120'000; offsetUs += 3700) {
			SCOPED_TRACE(testing::Message() << "stalled " << stallUs << " at " << offsetUs);
			run(1000);
			ASSERT_NEAR(rpm(), 1000, 10);
			runEvents(offsetUs);

			stall(stallUs);
			int wrongMs = 0;
			for (int ms = 0; ms < 500; ms += 5) {
				run(5);
				wrongMs += std::abs(rpm() - 1000) > 10 ? 5 : 0;
			}
			// A cycle is 120 ms. After a long stall the reading has also expired, up to half a turn before the next
			// edge.
			EXPECT_LE(wrongMs, 155);
			EXPECT_NEAR(rpm(), 1000, 10);
		}
	}
}

// Briefly late is only that: the pattern keeps its rhythm
TEST_F(TriggerEmulator, ShortStallKeepsTheRhythm) {
	start(1000);
	run(1000);
	EnableToothLogger();
	run(100);
	stall(5000);
	run(400);
	stall(8000);
	run(500);

	auto teeth = rises();
	EXPECT_NEAR(teeth.back() - teeth.front(), 1'010'000, 5000);
	EXPECT_NEAR(teeth.size(), 1.013f / 0.06f * 35, 3);
	EXPECT_NEAR(rpm(), 1000, 10);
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

// As above, but at a speed where a revolution takes less time than it's allowed to fall behind, so falling behind can't
// be what gets it back to the start of the pattern
TEST_F(TriggerEmulator, ShorterTriggerAtHighRpm) {
	for (int offsetUs : {1000, 3000, 5000}) {
		SCOPED_TRACE(offsetUs);
		setToothedWheel(60, 2);
		start(8000);
		run(1000);
		runEvents(offsetUs);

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

// Paused means nothing at all reaches the decoder, straight away
TEST_F(TriggerEmulator, ZeroRpmIsSilent) {
	for (int paused : {0, -100}) {
		SCOPED_TRACE(paused);
		start(1000);
		run(1000);
		EXPECT_NEAR(rpm(), 1000, 10);

		setTriggerEmulatorRPM(paused);
		EnableToothLogger();
		run(5000);
		EXPECT_EQ(getCompositeEvents().size(), 0u);
		EXPECT_EQ(rpm(), 0);
	}
}

// Setting a speed doesn't start it, but it's what it runs at when it is started
TEST_F(TriggerEmulator, RpmWhileStopped) {
	EnableToothLogger();
	setTriggerEmulatorRPM(700);
	run(2000);
	EXPECT_EQ(getCompositeEvents().size(), 0u);

	enableTriggerStimulator();
	run(2000);
	EXPECT_NEAR(rpm(), 700, 7);

	disableTriggerStimulator();
	run(100);
	EnableToothLogger();
	setTriggerEmulatorRPM(800);
	run(2000);
	EXPECT_EQ(getCompositeEvents().size(), 0u);
}

// Moving the wheel between the crank and the cam doesn't change the engine's speed
TEST_F(TriggerEmulator, WheelMovesBetweenCrankAndCam) {
	start(1000);
	run(1000);
	EXPECT_NEAR(rpm(), 1000, 10);

	for (bool onCam : {true, false}) {
		SCOPED_TRACE(onCam);
		engineConfiguration->skippedWheelOnCam = onCam;
		setToothedWheel(onCam ? 24 : 36, 1);
		run(3000);
		EXPECT_NEAR(rpm(), 1000, 10);
		EXPECT_TRUE(synced());
	}
}

// Played on output pins instead, for a wire back to the trigger inputs. Nothing goes straight in to the decoder.
TEST_F(TriggerEmulator, ExternalStimulation) {
	engineConfiguration->triggerSimulatorPins[0] = Gpio::G2;
	engineConfiguration->triggerSimulatorPins[1] = Gpio::G3;
	incrementGlobalConfigurationVersion();

	std::vector<int64_t> pinRises;
	int secondaryRises = 0;
	unitTestOutputPinObserver = [&](OutputPin& pin, bool state) {
		if (state && !pin.getLogicValue()) {
			if (&pin == &getTriggerEmulatorOutput(0)) {
				pinRises.push_back(getTimeNowUs());
			} else if (&pin == &getTriggerEmulatorOutput(1)) {
				secondaryRises++;
			}
		}
	};

	EnableToothLogger();
	setTriggerEmulatorRPM(600);
	enableExternalTriggerStimulator();
	run(1000);
	unitTestOutputPinObserver = nullptr;

	// 10 revolutions of 35 teeth, 2.78 ms apart or twice that at the gap
	EXPECT_NEAR(pinRises.size(), 350, 2);
	EXPECT_EQ(secondaryRises, 0);
	int gaps = 0;
	for (size_t i = 1; i < pinRises.size(); i++) {
		float teeth = (pinRises[i] - pinRises[i - 1]) / (100'000.0f / 36);
		EXPECT_NEAR(teeth, std::round(teeth), 0.01f);
		gaps += teeth > 1.5f;
	}
	EXPECT_NEAR(gaps, 10, 1);

	EXPECT_EQ(getCompositeEvents().size(), 0u);
	EXPECT_EQ(rpm(), 0);
}

// A burn rebuilds the trigger shape for plenty of settings that leave its pattern alone. Someone trying them out with
// the stimulator running shouldn't lose sync every time.
TEST_F(TriggerEmulator, BurnWithoutPatternChangeKeepsSync) {
	start(1000);
	run(1000);
	ASSERT_EQ(errors(), 0u);

	for (int i = 0; i < 20; i++) {
		SCOPED_TRACE(i);
		engineConfiguration->globalTriggerAngleOffset = 10 + i;
		incrementGlobalConfigurationVersion();

		for (int j = 0; j < 7; j++) {
			// Not a whole number of revolutions, so each burn is at a different point in one
			run(15);
			ASSERT_TRUE(synced());
			ASSERT_NEAR(rpm(), 1000, 10);
		}
	}

	EXPECT_EQ(errors(), 0u);
}

// Settings are written to the ECU as they're edited, but the trigger only follows at the next burn
TEST_F(TriggerEmulator, EditWithoutBurnChangesNothing) {
	start(1000);
	run(1000);

	engineConfiguration->skippedWheelOnCam = true;
	EnableToothLogger();
	run(1000);
	EXPECT_NEAR(rises().size(), 583, 3);

	engineConfiguration->skippedWheelOnCam = false;
	engineConfiguration->trigger.type = trigger_type_e::TT_MAZDA_MIATA_NA;
	EnableToothLogger();
	run(1000);
	EXPECT_NEAR(rises().size(), 583, 3);
}

// Some wheels only make sense on the crank, or on the cam, whatever the setting says
TEST_F(TriggerEmulator, WheelWithFixedLocation) {
	engineConfiguration->triggerSimulatorPins[0] = Gpio::G2;

	for (bool onCam : {false, true}) {
		for (auto type : {trigger_type_e::TT_36_2_2_2, trigger_type_e::TT_3_1_CAM}) {
			SCOPED_TRACE(testing::Message() << "on cam " << onCam << ", type " << (int)type);
			engineConfiguration->skippedWheelOnCam = onCam;
			eth.setTriggerType(type);

			const auto& pattern = engine->triggerCentral.triggerShape.pattern;
			int teeth = 0;
			for (int i = 0; i < pattern.edgeCount; i++) {
				teeth += pattern.doesChannelChange(0, i) && pattern.getChannelState(0, i);
			}

			int rises = 0;
			unitTestOutputPinObserver = [&](OutputPin& pin, bool state) {
				rises += &pin == &getTriggerEmulatorOutput(0) && state && !pin.getLogicValue();
			};

			// 100 turns of the crank, so 50 of the cam
			setTriggerEmulatorRPM(1000);
			enableExternalTriggerStimulator();
			run(6000);
			unitTestOutputPinObserver = nullptr;
			EXPECT_NEAR(rises, teeth * (type == trigger_type_e::TT_36_2_2_2 ? 100 : 50), 2);

			disableTriggerStimulator();
		}
	}
}

// The setting holds 16 bits and no sign. Whatever is asked for has to still mean the same after a burn or a restart.
TEST_F(TriggerEmulator, RpmOutOfRange) {
	start(1000);
	run(1000);

	for (int silent : {-1, -100, -100'000}) {
		SCOPED_TRACE(silent);
		setTriggerEmulatorRPM(silent);
		EXPECT_EQ(engineConfiguration->triggerSimulatorRpm, 0);
		EnableToothLogger();

		incrementGlobalConfigurationVersion();
		run(100);
		disableTriggerStimulator();
		enableTriggerStimulator();
		run(100);
		EXPECT_EQ(getCompositeEvents().size(), 0u);
	}

	setTriggerEmulatorRPM(70'000);
	EXPECT_EQ(engineConfiguration->triggerSimulatorRpm, 30'000);
}

// How TunerStudio sets the speed
TEST_F(TriggerEmulator, RpmFollowsBurn) {
	start(1000);
	run(1000);

	engineConfiguration->triggerSimulatorRpm = 2000;
	run(1000);
	EXPECT_NEAR(rpm(), 1000, 10);

	incrementGlobalConfigurationVersion();
	run(1000);
	EXPECT_NEAR(rpm(), 2000, 20);

	engineConfiguration->triggerSimulatorRpm = 0;
	incrementGlobalConfigurationVersion();
	EnableToothLogger();
	run(3000);
	EXPECT_EQ(getCompositeEvents().size(), 0u);
}

// With no pattern there's nothing to play, until there is one
TEST_F(TriggerEmulator, EmptyPattern) {
	engine->triggerCentral.triggerShape.pattern.edgeCount = 0;
	start(1000);
	EnableToothLogger();
	run(1000);
	EXPECT_EQ(getCompositeEvents().size(), 0u);

	setToothedWheel(60, 2);
	run(2000);
	EXPECT_NEAR(rpm(), 1000, 10);

	// And if it goes away while playing
	engine->triggerCentral.triggerShape.pattern.edgeCount = 0;
	EnableToothLogger();
	run(1000);
	EXPECT_EQ(getCompositeEvents().size(), 0u);
}

// The trigger inputs are inverted once by the stimulator and once by the decoder, so it still makes sense of them
TEST_F(TriggerEmulator, InvertedInputs) {
	engineConfiguration->invertPrimaryTriggerSignal = true;
	engineConfiguration->invertSecondaryTriggerSignal = true;
	eth.setTriggerType(trigger_type_e::TT_MAZDA_MIATA_NA);
	start(1000);
	run(3000);
	EXPECT_NEAR(rpm(), 1000, 10);
	EXPECT_TRUE(synced());
	EXPECT_EQ(errors(), 0u);
}

// Both pins follow both channels of the pattern, and neither moves while it's going straight in to the decoder
TEST_F(TriggerEmulator, ExternalStimulationSecondChannel) {
	engineConfiguration->triggerSimulatorPins[0] = Gpio::G2;
	engineConfiguration->triggerSimulatorPins[1] = Gpio::G3;
	eth.setTriggerType(trigger_type_e::TT_MAZDA_MIATA_NA);
	const auto& pattern = engine->triggerCentral.triggerShape.pattern;

	int edges[2] = {};
	unitTestOutputPinObserver = [&](OutputPin& pin, bool state) {
		for (size_t i = 0; i < 2; i++) {
			edges[i] += &pin == &getTriggerEmulatorOutput(i) && state != pin.getLogicValue();
		}
	};

	setTriggerEmulatorRPM(1200);
	enableTriggerStimulator();
	run(1000);
	EXPECT_EQ(edges[0], 0);
	EXPECT_EQ(edges[1], 0);

	// 10 engine cycles
	enableExternalTriggerStimulator();
	run(1000);
	unitTestOutputPinObserver = nullptr;

	for (int channel = 0; channel < 2; channel++) {
		int expected = 0;
		for (int i = 0; i < pattern.edgeCount; i++) {
			expected += pattern.doesChannelChange(channel, i);
		}
		ASSERT_GT(expected, 0);
		EXPECT_NEAR(edges[channel], 10 * expected, 2);
	}
}
