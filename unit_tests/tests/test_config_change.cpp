/**
 * Settings changed by a burn (incrementGlobalConfigurationVersion) must take effect the same way they
 * would after a reboot with those settings.
 */

#include "pch.h"

#include "config_steps.h"

// Changing only the firing order must rebuild the cylinder layout: count, and each cylinder's angle
TEST(ConfigChange, FiringOrderRebuildsCylinders) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	ASSERT_EQ(FO_1_3_4_2, engineConfiguration->firingOrder);
	ASSERT_EQ(4u, engine->engineState.cylinderCount);

	// Pretend an ignition schedule was built for the old layout
	engine->ignitionEvents.isReady = true;

	engineConfiguration->firingOrder = FO_1_5_3_6_2_4;
	incrementGlobalConfigurationVersion();

	EXPECT_EQ(6u, engine->engineState.cylinderCount);

	// The old schedule only has 4 cylinders set up, it has to be rebuilt
	EXPECT_FALSE(engine->ignitionEvents.isReady);

	// Each cylinder fires 120 degrees after the previous one in the firing order
	for (size_t i = 0; i < 6; i++) {
		size_t cylinder = getCylinderNumberAtIndex(i);
		EXPECT_NEAR(120.0f * i, engine->cylinders[cylinder].getAngleOffset(), 1e-3) << "index " << i;
	}
}

extern float getTachFreq();

// A tach pin assigned by a burn, rather than present at startup, drives the tach
TEST(ConfigChange, TachometerPinAssigned) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	ASSERT_FALSE(isBrainPinValid(engineConfiguration->tachOutputPin));

	engineConfiguration->tachPulsePerRev = 2;
	Sensor::setMockValue(SensorType::Rpm, 1500);

	engineConfiguration->tachOutputPin = Gpio::A8;
	incrementGlobalConfigurationVersion();

	engine->periodicFastCallback();

	// 1500 rpm, 2 pulses per rev
	EXPECT_NEAR(50, getTachFreq(), 1e-3);
}

// ...and removing it again stops it
TEST(ConfigChange, TachometerPinRemoved) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->tachPulsePerRev = 2;
	engineConfiguration->tachOutputPin = Gpio::A8;
	incrementGlobalConfigurationVersion();

	Sensor::setMockValue(SensorType::Rpm, 1500);
	engine->periodicFastCallback();
	ASSERT_NEAR(50, getTachFreq(), 1e-3);

	engineConfiguration->tachOutputPin = Gpio::Unassigned;
	incrementGlobalConfigurationVersion();

	// No longer updated
	Sensor::setMockValue(SensorType::Rpm, 3000);
	engine->periodicFastCallback();
	EXPECT_NEAR(50, getTachFreq(), 1e-3);
}

// What a configuration step does with its PWM: stop() if it isn't wanted, then startIfWanted()
TEST(ConfigChange, PwmFollowsWanted) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	SimplePwm pwm("test");
	OutputPin pin;

	// Not wanted: nothing starts
	pwm.startIfWanted(false, "test", &pin, 100, 0);
	EXPECT_FALSE(pwm.isRunning());

	pwm.startIfWanted(true, "test", &pin, 100, 0);
	EXPECT_TRUE(pwm.isRunning());

	// Stopped with the output active: it doesn't stay there
	pwm.setSimplePwmDutyCycle(1);
	EXPECT_TRUE(pin.getLogicValue());
	pwm.stop();
	EXPECT_FALSE(pwm.isRunning());
	EXPECT_FALSE(pin.getLogicValue());

	// Stopping it again, as every burn does while it isn't wanted, does nothing
	pwm.stop();
	EXPECT_FALSE(pwm.isRunning());
}

// A burn that doesn't change anything mustn't disturb it. One that changes the frequency only does that.
TEST(ConfigChange, RunningPwmOnlyFollowsFrequency) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setTimeNowUs(1'000'000);

	SimplePwm pwm("test");
	OutputPin pin;
	pwm.startIfWanted(true, "test", &pin, 100, 0);
	pwm.setSimplePwmDutyCycle(0.6);
	eth.moveTimeForwardAndInvokeEventsUs(13'000);
	EXPECT_TRUE(pin.getLogicValue());

	// Not started again, which would begin a new cycle, and the starting duty isn't applied
	pwm.startIfWanted(true, "test", &pin, 100, 0);
	EXPECT_TRUE(pin.getLogicValue());
	eth.moveTimeForwardAndInvokeEventsUs(2'500);
	EXPECT_TRUE(pin.getLogicValue());
	eth.moveTimeForwardAndInvokeEventsUs(1'000);
	EXPECT_FALSE(pin.getLogicValue());

	// 100 Hz until the end of this cycle, at 20 ms, then 50 Hz with the same duty
	pwm.startIfWanted(true, "test", &pin, 50, 0);
	eth.moveTimeForwardAndInvokeEventsUs(4'500);
	EXPECT_TRUE(pin.getLogicValue());
	eth.moveTimeForwardAndInvokeEventsUs(10'000);
	EXPECT_TRUE(pin.getLogicValue());
	eth.moveTimeForwardAndInvokeEventsUs(2'000);
	EXPECT_FALSE(pin.getLogicValue());

	pwm.stop();
}

// Started again after a stop, it starts at the duty it's given, not at whatever it was doing when it stopped
TEST(ConfigChange, PwmRestartsAtItsStartingDuty) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setTimeNowUs(1'000'000);

	OutputPin pin;
	SimplePwm pwm("test");

	pwm.startIfWanted(true, "test", &pin, 100, 0);
	pwm.setSimplePwmDutyCycle(1);
	EXPECT_TRUE(pin.getLogicValue());

	pwm.stop();
	EXPECT_FALSE(pin.getLogicValue());

	pwm.startIfWanted(true, "test", &pin, 100, 0);
	EXPECT_FALSE(pin.getLogicValue());

	eth.moveTimeForwardAndInvokeEventsUs(50'000);
	EXPECT_FALSE(pin.getLogicValue());

	pwm.stop();
}

TEST(ConfigChange, PwmRefusedFrequencyIsNotRunning) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	SimplePwm pwm("test");
	OutputPin pin;

	// startSimplePwm refuses this, so it must not count as running
	pwm.startIfWanted(true, "test", &pin, 0, 0);
	EXPECT_FALSE(pwm.isRunning());

	// NAN starts paused, waiting for a frequency
	pwm.startIfWanted(true, "test", &pin, NAN, 0);
	EXPECT_TRUE(pwm.isRunning());

	pwm.stop();
}

// A per-cylinder timing offset changes the odd-fire decision, which is cached
TEST(ConfigChange, CylinderTimingOffsetUpdatesOddFire) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	ASSERT_FALSE(engine->engineState.useOddFireWastedSpark);

	engineConfiguration->timing_offset_cylinder[1] = 10;
	incrementGlobalConfigurationVersion();

	EXPECT_TRUE(engine->engineState.useOddFireWastedSpark);
}

#include "gppwm.h"
#include "trigger_emulator_algo.h"
#include "trigger_input.h"

// An on-off GPPWM channel whose table always asks for 100%
static void setUpGppwmChannel(gppwm_channel& cfg, brain_pin_e pin, uint16_t frequency) {
	cfg.pin = pin;
	cfg.pwmFrequency = frequency;
	cfg.dutyIfError = 100;
	cfg.onAboveDuty = 50;
	cfg.offBelowDuty = 40;

	for (auto& row : cfg.table) {
		for (auto& cell : row) {
			cell = 100;
		}
	}
}

// A GPPWM pin assigned by a burn, rather than present at startup, is driven
TEST(ConfigChange, GppwmPinAssigned) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	auto& pin = enginePins.gppwmPins[0];
	ASSERT_FALSE(pin.isInitialized());

	setUpGppwmChannel(engineConfiguration->gppwm[0], Gpio::G1, 0);
	incrementGlobalConfigurationVersion();
	updateGppwm();

	EXPECT_TRUE(pin.isInitialized());
	EXPECT_EQ(100, engine->outputChannels.gppwmOutput[0]);
	EXPECT_TRUE(pin.getLogicValue());
}

// Startup sets GPPWM up from scratch: a channel an earlier start attached (on the ECU there is none, but in unit
// tests these statics outlive each test's config) is forgotten, not updated from a config that's gone
TEST(ConfigChange, GppwmStartupForgetsEarlierChannels) {
	{
		// On the heap, so that a channel still using its config afterwards is a use-after-free that ASan always catches
		auto earlier = std::make_unique<EngineTestHelper>(engine_type_e::TEST_ENGINE);
		setUpGppwmChannel(engineConfiguration->gppwm[0], Gpio::G1, 0);
		incrementGlobalConfigurationVersion();
		updateGppwm();
		ASSERT_EQ(100, engine->outputChannels.gppwmOutput[0]);
	}

	// No GPPWM pins here: nothing to update
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	updateGppwm();
	EXPECT_EQ(0, engine->outputChannels.gppwmOutput[0]);
}

// ...and removing it again releases the pin and stops updating the channel
TEST(ConfigChange, GppwmPinRemoved) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	auto& pin = enginePins.gppwmPins[0];

	setUpGppwmChannel(engineConfiguration->gppwm[0], Gpio::G1, 0);
	incrementGlobalConfigurationVersion();
	updateGppwm();
	ASSERT_EQ(100, engine->outputChannels.gppwmOutput[0]);

	engineConfiguration->gppwm[0].pin = Gpio::Unassigned;
	incrementGlobalConfigurationVersion();
	updateGppwm();

	EXPECT_FALSE(pin.isInitialized());
	EXPECT_EQ(0, engine->outputChannels.gppwmOutput[0]);
}

// The main loop can update GPPWM in the middle of a burn, while the channels are detached: the output holds its state,
// and so does what's logged
TEST(ConfigChange, GppwmUpdatedDuringBurn) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	auto& pin = enginePins.gppwmPins[0];

	setUpGppwmChannel(engineConfiguration->gppwm[0], Gpio::G1, 0);
	incrementGlobalConfigurationVersion();
	updateGppwm();
	ASSERT_EQ(100, engine->outputChannels.gppwmOutput[0]);

	configStepsBeginChange();
	updateGppwm();
	EXPECT_TRUE(pin.getLogicValue());
	EXPECT_EQ(100, engine->outputChannels.gppwmOutput[0]);
	configStepsFinishChange();
}

// Startup stopped short (validateConfig() rejected the tune): a burn is only saved, and says that it needs a restart
TEST(ConfigChange, BurnAfterFailedStartupNeedsReboot) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	incrementGlobalConfigurationVersion();
	EXPECT_FALSE(engine->outputChannels.rebootRequired);

	configStepsReset();
	setUpGppwmChannel(engineConfiguration->gppwm[0], Gpio::G1, 0);
	incrementGlobalConfigurationVersion();
	EXPECT_TRUE(engine->outputChannels.rebootRequired);
	EXPECT_FALSE(enginePins.gppwmPins[0].isInitialized());
}

// Switching a channel from PWM to on-off (frequency 0) drives the pin directly
TEST(ConfigChange, GppwmPwmToOnOff) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	auto& pin = enginePins.gppwmPins[0];

	setUpGppwmChannel(engineConfiguration->gppwm[0], Gpio::G1, 100);
	incrementGlobalConfigurationVersion();
	updateGppwm();

	// Whatever the PWM left it at: from here only the on-off logic drives it (time doesn't move)
	pin.setValue(false);

	engineConfiguration->gppwm[0].pwmFrequency = 0;
	incrementGlobalConfigurationVersion();
	updateGppwm();

	EXPECT_TRUE(pin.getLogicValue());
}

// No gears any more: the detected gear isn't neutral, it doesn't exist
TEST(ConfigChange, GearsRemoved) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	for (int i = 0; i < 5; i++) {
		engineConfiguration->gearRatio[i] = 5 - i;
	}
	engineConfiguration->totalGearsCount = 5;
	incrementGlobalConfigurationVersion();
	EXPECT_TRUE(Sensor::hasSensor(SensorType::DetectedGear));

	engineConfiguration->totalGearsCount = 0;
	incrementGlobalConfigurationVersion();
	EXPECT_FALSE(Sensor::hasSensor(SensorType::DetectedGear));

	engineConfiguration->totalGearsCount = 5;
	incrementGlobalConfigurationVersion();
	EXPECT_TRUE(Sensor::hasSensor(SensorType::DetectedGear));
}

// Boost control enabled at boot without a pin did nothing: assigning the pin by burn must start it
TEST(ConfigChange, BoostPinAssigned) {
	EngineTestHelper eth(
			engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) { cfg->isBoostControlEnabled = true; });
	auto& controller = engine->module<BoostController>().unmock();
	ASSERT_FALSE(controller.hasInit());

	engineConfiguration->boostControlPin = Gpio::G2;
	incrementGlobalConfigurationVersion();

	EXPECT_TRUE(controller.hasInit());
	EXPECT_TRUE(enginePins.boostPin.isInitialized());
}

// Enabling boost control by burn starts it too
TEST(ConfigChange, BoostEnabled) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) {
		cfg->isBoostControlEnabled = false;
		cfg->boostControlPin = Gpio::G2;
	});
	auto& controller = engine->module<BoostController>().unmock();
	ASSERT_FALSE(controller.hasInit());

	engineConfiguration->isBoostControlEnabled = true;
	incrementGlobalConfigurationVersion();

	EXPECT_TRUE(controller.hasInit());
}

TEST(ConfigChange, VvtPinAssignedMovedRemoved) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	auto& pin = enginePins.vvtPins[0];
	ASSERT_FALSE(pin.isInitialized());

	engineConfiguration->vvtPins[0] = Gpio::G3;
	incrementGlobalConfigurationVersion();
	EXPECT_TRUE(pin.isInitialized());

	// Moved: the old pin is free for something else
	engineConfiguration->vvtPins[0] = Gpio::G4;
	engineConfiguration->gppwm[0].pin = Gpio::G3;
	incrementGlobalConfigurationVersion();
	EXPECT_TRUE(pin.isInitialized());
	EXPECT_TRUE(enginePins.gppwmPins[0].isInitialized());

	engineConfiguration->vvtPins[0] = Gpio::Unassigned;
	incrementGlobalConfigurationVersion();
	EXPECT_FALSE(pin.isInitialized());
}

// A burn that doesn't change an output's pin leaves the output alone: still held, still at its level
TEST(ConfigChange, OutputPinUnchangedKeepsState) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) { cfg->fuelPumpPin = Gpio::G5; });
	auto& pin = enginePins.fuelPumpRelay;
	ASSERT_TRUE(pin.isInitialized());

	pin.setValue(1);
	ASSERT_TRUE(efiReadPin(Gpio::G5));

	engineConfiguration->tachPulsePerRev = 3;
	incrementGlobalConfigurationVersion();

	EXPECT_TRUE(pin.isInitialized());
	EXPECT_TRUE(pin.getLogicValue());
	EXPECT_TRUE(efiReadPin(Gpio::G5));
}

// Moving an output drives the new pin, and no longer the old one
TEST(ConfigChange, OutputPinMoved) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) { cfg->fuelPumpPin = Gpio::G5; });
	auto& pin = enginePins.fuelPumpRelay;

	engineConfiguration->fuelPumpPin = Gpio::G6;
	incrementGlobalConfigurationVersion();
	ASSERT_TRUE(pin.isInitialized());

	pin.setValue(1);
	EXPECT_TRUE(efiReadPin(Gpio::G6));
	EXPECT_FALSE(efiReadPin(Gpio::G5));

	engineConfiguration->fuelPumpPin = Gpio::Unassigned;
	incrementGlobalConfigurationVersion();
	EXPECT_FALSE(pin.isInitialized());
}

// Changing only an output's mode sets it up again in the new mode
TEST(ConfigChange, OutputPinModeChanged) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) { cfg->fuelPumpPin = Gpio::G5; });
	auto& pin = enginePins.fuelPumpRelay;
	ASSERT_FALSE(efiReadPin(Gpio::G5));

	engineConfiguration->fuelPumpPinMode = OM_INVERTED;
	incrementGlobalConfigurationVersion();

	// Off, which an inverted output drives high
	EXPECT_TRUE(pin.isInitialized());
	EXPECT_FALSE(pin.getLogicValue());
	EXPECT_TRUE(efiReadPin(Gpio::G5));
}

// Turning boost control off by burn leaves its output held and low, not wherever the last PWM edge left it
TEST(ConfigChange, BoostDisabledLeavesOutputLow) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) {
		cfg->isBoostControlEnabled = true;
		cfg->boostControlPin = Gpio::G2;
	});
	auto& pin = enginePins.boostPin;
	ASSERT_TRUE(pin.isInitialized());

	// The PWM left it high
	pin.setValue(1);

	engineConfiguration->isBoostControlEnabled = false;
	incrementGlobalConfigurationVersion();

	EXPECT_TRUE(pin.isInitialized());
	EXPECT_FALSE(pin.getLogicValue());
	EXPECT_FALSE(efiReadPin(Gpio::G2));
}

static const char* pinOwner(brain_pin_e pin) {
	return getBrainUsedPin(brainPin_to_index(pin));
}

// Switch inputs only change hands when their pin or mode changes. A burn that left them alone used to release and
// re-claim the brake switch every time.
TEST(ConfigChange, SwitchInputsFollowPins) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) {
		cfg->brakePedalPin = Gpio::G7;
		cfg->clutchUpPin = Gpio::G9;
	});
	EXPECT_STREQ("brake pedal switch", pinOwner(Gpio::G7));
	EXPECT_STREQ("clutch up switch", pinOwner(Gpio::G9));

	// Unrelated burn: still held, and no "pin already used" from claiming it again
	engineConfiguration->tachPulsePerRev = 3;
	incrementGlobalConfigurationVersion();
	EXPECT_FALSE(hasFirmwareError());
	EXPECT_STREQ("brake pedal switch", pinOwner(Gpio::G7));

	// Moved: the old pins are free for something else
	engineConfiguration->brakePedalPin = Gpio::G10;
	engineConfiguration->clutchUpPin = Gpio::G12;
	incrementGlobalConfigurationVersion();
	EXPECT_EQ(nullptr, pinOwner(Gpio::G7));
	EXPECT_EQ(nullptr, pinOwner(Gpio::G9));
	EXPECT_STREQ("brake pedal switch", pinOwner(Gpio::G10));
	EXPECT_STREQ("clutch up switch", pinOwner(Gpio::G12));

	// Mode only: set up again on the same pin
	engineConfiguration->brakePedalPinMode = PI_PULLUP;
	incrementGlobalConfigurationVersion();
	EXPECT_FALSE(hasFirmwareError());
	EXPECT_STREQ("brake pedal switch", pinOwner(Gpio::G10));

	// One pin handed from one switch to another in a single burn
	engineConfiguration->brakePedalPin = Gpio::Unassigned;
	engineConfiguration->clutchDownPin = Gpio::G10;
	incrementGlobalConfigurationVersion();
	EXPECT_FALSE(hasFirmwareError());
	EXPECT_STREQ("clutch down switch", pinOwner(Gpio::G10));

	engineConfiguration->clutchDownPin = Gpio::Unassigned;
	engineConfiguration->clutchUpPin = Gpio::Unassigned;
	incrementGlobalConfigurationVersion();
	EXPECT_EQ(nullptr, pinOwner(Gpio::G10));
	EXPECT_EQ(nullptr, pinOwner(Gpio::G12));
}

TEST(ConfigChange, TriggerEmulatorPinsFollowPins) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) {
		cfg->triggerSimulatorPins[0] = Gpio::G2;
		cfg->triggerSimulatorPins[1] = Gpio::Unassigned;
	});
	auto& crank = getTriggerEmulatorOutput(0);
	auto& cam = getTriggerEmulatorOutput(1);
	EXPECT_TRUE(crank.isConfiguredAs(Gpio::G2, OM_DEFAULT));
	EXPECT_FALSE(cam.isInitialized());

	engineConfiguration->triggerSimulatorPins[0] = Gpio::G3;
	engineConfiguration->triggerSimulatorPins[1] = Gpio::G2;
	incrementGlobalConfigurationVersion();
	EXPECT_TRUE(crank.isConfiguredAs(Gpio::G3, OM_DEFAULT));
	EXPECT_TRUE(cam.isConfiguredAs(Gpio::G2, OM_DEFAULT));

	engineConfiguration->triggerSimulatorPins[0] = Gpio::Unassigned;
	engineConfiguration->triggerSimulatorPins[1] = Gpio::Unassigned;
	incrementGlobalConfigurationVersion();
	EXPECT_FALSE(crank.isInitialized());
	EXPECT_FALSE(cam.isInitialized());
}

// A trigger input is only turned off and on again when its pin changes: an unrelated burn leaves the crank input
// listening
TEST(ConfigChange, TriggerInputsFollowPins) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) {
		cfg->triggerInputPins[0] = Gpio::C6;
		cfg->triggerInputPins[1] = Gpio::Unassigned;
		cfg->camInputs[0] = Gpio::E11;
	});
	EXPECT_EQ(Gpio::C6, getTriggerInputPin(0, true));
	EXPECT_EQ(Gpio::Unassigned, getTriggerInputPin(1, true));
	EXPECT_EQ(Gpio::E11, getTriggerInputPin(0, false));

	engineConfiguration->tachPulsePerRev = 3;
	incrementGlobalConfigurationVersion();
	EXPECT_EQ(Gpio::C6, getTriggerInputPin(0, true));

	// Crank moves onto the cam's old pin, and the cam moves on, in one burn
	engineConfiguration->triggerInputPins[0] = Gpio::E11;
	engineConfiguration->camInputs[0] = Gpio::E12;
	incrementGlobalConfigurationVersion();
	EXPECT_FALSE(hasFirmwareError());
	EXPECT_EQ(Gpio::E11, getTriggerInputPin(0, true));
	EXPECT_EQ(Gpio::E12, getTriggerInputPin(0, false));

	engineConfiguration->camInputs[0] = Gpio::Unassigned;
	incrementGlobalConfigurationVersion();
	EXPECT_EQ(Gpio::Unassigned, getTriggerInputPin(0, false));
	EXPECT_EQ(Gpio::E11, getTriggerInputPin(0, true));
}

// The modules' configuration hooks run at startup too, not only on a burn: gear thresholds are there without one
TEST(ConfigChange, ModuleHooksRunAtStartup) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) {
		cfg->totalGearsCount = 2;
		cfg->gearRatio[0] = 3;
		cfg->gearRatio[1] = 2;
	});

	EXPECT_TRUE(Sensor::hasSensor(SensorType::DetectedGear));

	auto& gears = engine->module<GearDetector>().unmock();
	EXPECT_EQ(1u, gears.determineGearFromRatio(3));
	EXPECT_EQ(2u, gears.determineGearFromRatio(2));
}

// A burn that changes the trigger rebuilds its shape and flags the schedules for a rebuild; one that doesn't
// change it leaves both alone
TEST(ConfigChange, TriggerShapeFollowsBurn) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	auto& tc = engine->triggerCentral;

	EXPECT_FALSE(tc.isTriggerConfigChanged());
	int version = tc.triggerShape.version;

	engineConfiguration->trigger.type = trigger_type_e::TT_TOOTHED_WHEEL_60_2;
	setCrankOperationMode();
	incrementGlobalConfigurationVersion();

	EXPECT_GT(tc.triggerShape.version, version);
	EXPECT_EQ(trigger_type_e::TT_TOOTHED_WHEEL_60_2, tc.primaryTriggerConfiguration.TriggerType.type);
	EXPECT_TRUE(tc.isTriggerConfigChanged());

	// What the engine does on its next cycle
	tc.checkIfTriggerConfigChanged();
	version = tc.triggerShape.version;

	engineConfiguration->cranking.rpm = 400;
	incrementGlobalConfigurationVersion();

	EXPECT_EQ(version, tc.triggerShape.version);
	EXPECT_FALSE(tc.isTriggerConfigChanged());
}

// The number of overridden trigger gaps is part of the shape too
TEST(ConfigChange, TriggerGapOverrideCountRebuildsShape) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// 36-1: the missing tooth, then the normal tooth before it. Only the first used
	engineConfiguration->trigger.type = trigger_type_e::TT_TOOTHED_WHEEL_36_1;
	setCrankOperationMode();
	engineConfiguration->overrideTriggerGaps = true;
	engineConfiguration->gapTrackingLengthOverride = 1;
	engineConfiguration->triggerGapOverrideFrom[0] = 1.5;
	engineConfiguration->triggerGapOverrideTo[0] = 3;
	engineConfiguration->triggerGapOverrideFrom[1] = 0.6;
	engineConfiguration->triggerGapOverrideTo[1] = 1.4;
	incrementGlobalConfigurationVersion();

	auto& shape = engine->triggerCentral.triggerShape;

	ASSERT_FALSE(shape.shapeDefinitionError);
	EXPECT_TRUE(std::isnan(shape.syncronizationRatioFrom[1]));

	engineConfiguration->gapTrackingLengthOverride = 2;
	incrementGlobalConfigurationVersion();

	EXPECT_FALSE(shape.shapeDefinitionError);
	EXPECT_NEAR(0.6, shape.syncronizationRatioFrom[1], 1e-3);
	EXPECT_NEAR(1.4, shape.syncronizationRatioTo[1], 1e-3);
}
