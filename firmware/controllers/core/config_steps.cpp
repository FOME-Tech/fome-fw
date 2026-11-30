/**
 * @file config_steps.cpp
 *
 * The configuration sequence: what's set up from the configuration, in dependency order. Startup and
 * burn both run through this list, see config_sequence.h.
 *
 * Subsystems not listed here yet are still started by their init functions in initHardware() and
 * commonInitEngineController(), and reconfigured (or not) by the callbacks in
 * incrementGlobalConfigurationVersion() and the modules' onConfigurationChange hooks.
 */

#include "pch.h"

#include "config_steps.h"
#include "hardware.h"
#include "init.h"
#include "can_hw.h"
#include "can_vss.h"
#include "can_imu.h"
#include "software_knock.h"
#include "tachometer.h"
#include "speedometer.h"
#include "alternator_controller.h"
#include "fan_control.h"
#include "start_stop.h"
#include "gppwm.h"
#include "boost_control.h"
#include "vvt.h"
#include "idle_hardware.h"
#include "debounce.h"
#include "idle_thread.h"
#include "clutch_state.h"
#include "trigger_emulator_algo.h"
#include "trigger_input.h"
#include "electronic_throttle.h"

// Weak link a stub so that every board doesn't have to implement this function
__attribute__((weak)) void boardOnConfigurationChange() {}

static void startBoard(const engine_configuration_s* /*prev*/) {
	boardOnConfigurationChange();
}

static void startModules(const engine_configuration_s* prev) {
	engine->engineModules.apply_all([prev](auto& m) { m.onConfigurationChange(prev); });
}

static constexpr ConfigStep configSteps[] = {
		// Hardware phase: initHardware()

		// First, so that it stops after and starts before everything that drives one of these pins
		{"output pins", BootPhase::Hardware, ApplyWhen::Immediately, stopOutputPins, startOutputPins, nullptr},

		// Board-specific outputs that condition inputs (alphax pull-ups and pull-downs), before the inputs start
		{"board", BootPhase::Hardware, ApplyWhen::Immediately, nullptr, startBoard, nullptr},

#if EFI_EMULATE_POSITION_SENSORS
		{"trigger emulator",
		 BootPhase::Hardware,
		 ApplyWhen::Immediately,
		 stopTriggerEmulator,
		 startTriggerEmulator,
		 nullptr},
#endif // EFI_EMULATE_POSITION_SENSORS

		{"pedal switches", BootPhase::Hardware, ApplyWhen::Immediately, stopPedalPins, startPedalPins, nullptr},
		{"clutch switches", BootPhase::Hardware, ApplyWhen::Immediately, stopClutchPins, startClutchPins, nullptr},

#if EFI_SHAFT_POSITION_INPUT
		{"trigger inputs", BootPhase::Hardware, ApplyWhen::Immediately, stopTriggerInputs, startTriggerInputs, nullptr},
#endif // EFI_SHAFT_POSITION_INPUT

#if EFI_SOFTWARE_KNOCK
		{"software knock", BootPhase::Hardware, ApplyWhen::Immediately, nullptr, startSoftwareKnock, nullptr},
#endif // EFI_SOFTWARE_KNOCK

#if EFI_CAN_SUPPORT
		{"CAN", BootPhase::Hardware, ApplyWhen::RebootOnly, nullptr, startCan, canNeedsReboot},
		// Registers vehicle speed like the wired VSS in "sensors" does. Being earlier in the list, it stops
		// after and starts before the sensors, so either can hand vehicle speed to the other in one burn.
		{"CAN VSS", BootPhase::Hardware, ApplyWhen::Immediately, stopCanVss, startCanVss, nullptr},
		{"CAN IMU", BootPhase::Hardware, ApplyWhen::Immediately, stopCanImu, startCanImu, nullptr},
#endif // EFI_CAN_SUPPORT

// Controller phase: commonInitEngineController()
#if EFI_ENGINE_CONTROL
		{"cylinder layout", BootPhase::Controller, ApplyWhen::Immediately, nullptr, startCylinderLayout, nullptr},
#endif // EFI_ENGINE_CONTROL

		{"sensors",
		 BootPhase::Controller,
		 ApplyWhen::Immediately,
		 stopConfiguredSensors,
		 startConfiguredSensors,
		 nullptr},
		// Follows the MAP sensor's input
		{"fast ADC channels", BootPhase::Controller, ApplyWhen::Immediately, nullptr, startFastAdcChannels, nullptr},

		{"GPPWM", BootPhase::Controller, ApplyWhen::Immediately, stopGpPwm, startGpPwm, nullptr},
		{"tachometer", BootPhase::Controller, ApplyWhen::Immediately, stopTachometer, startTachometer, nullptr},
		{"speedometer", BootPhase::Controller, ApplyWhen::Immediately, stopSpeedometer, startSpeedometer, nullptr},

#if EFI_ALTERNATOR_CONTROL
		{"alternator output",
		 BootPhase::Controller,
		 ApplyWhen::Immediately,
		 stopAlternatorOutput,
		 startAlternatorOutput,
		 nullptr},
#endif // EFI_ALTERNATOR_CONTROL

// Unit tests give the fan controllers a mock PWM instead
#if EFI_ENGINE_CONTROL && !EFI_UNIT_TEST
		{"fan PWM", BootPhase::Controller, ApplyWhen::Immediately, stopFanPwm, startFanPwm, nullptr},
#endif

#if EFI_ENGINE_CONTROL
		{"boost control", BootPhase::Controller, ApplyWhen::Immediately, stopBoostControl, startBoostControl, nullptr},
#endif

#if EFI_VVT_PID
		{"VVT outputs", BootPhase::Controller, ApplyWhen::Immediately, stopVvtOutputs, startVvtOutputs, nullptr},
#endif

// The idle valve hardware doesn't exist in unit tests
#if EFI_IDLE_CONTROL && !EFI_UNIT_TEST
		{"idle hardware", BootPhase::Controller, ApplyWhen::Immediately, stopIdleHardware, startIdleHardware, nullptr},
#endif

		{"start/stop button", BootPhase::Controller, ApplyWhen::Immediately, nullptr, startStartStopButton, nullptr},

		// The buttons are set up by their own init() at startup (the start/stop button above, initSensors()); a burn
		// moves them to their new pins
		{"button inputs", BootPhase::Controller, ApplyWhen::Immediately, stopButtonInputs, startButtonInputs, nullptr},

// Late phase: the end of commonInitEngineController()

#if EFI_ELECTRONIC_THROTTLE_BODY
		// After the sensors: a throttle without its pedal or TPS registered releases its motor
		{"electronic throttle", BootPhase::Late, ApplyWhen::Immediately, nullptr, startElectronicThrottle, nullptr},
#endif // EFI_ELECTRONIC_THROTTLE_BODY

		// The modules' onConfigurationChange hooks: last, so they see everything else set up for the new configuration
		{"modules", BootPhase::Late, ApplyWhen::Immediately, nullptr, startModules, nullptr},
};

static ConfigSequence sequence(configSteps);

#if !EFI_UNIT_TEST
static chibios_rt::Mutex configChangeMutex;

ConfigChangeLock::ConfigChangeLock() {
	configChangeMutex.lock();
}

ConfigChangeLock::~ConfigChangeLock() {
	configChangeMutex.unlock();
}
#else
ConfigChangeLock::ConfigChangeLock() {}
ConfigChangeLock::~ConfigChangeLock() {}
#endif

static void publishStatus() {
#if EFI_TUNER_STUDIO
	engine->outputChannels.rebootRequired = sequence.isRebootRequired();
#endif
}

static bool startupFinished = false;

void configStepsBoot(BootPhase phase) {
	sequence.boot(phase);
	publishStatus();
}

void configStepsStartupFinished() {
	// The configuration everything started with: the next burn compares with it
	rememberCurrentConfiguration();

	startupFinished = true;
}

bool isStartupFinished() {
	return startupFinished;
}

#if EFI_UNIT_TEST
void configStepsReset() {
	startupFinished = false;
}
#endif

void configStepsBeginChange(const engine_configuration_s* prev) {
	sequence.beginChange(prev);
}

void configStepsFinishChange(const engine_configuration_s* prev) {
	sequence.finishChange(prev);

	if (sequence.isRebootRequired()) {
		efiPrintf("Some configuration changes need a reboot to take effect");
	}

	publishStatus();
}
