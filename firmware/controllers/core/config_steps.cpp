/**
 * @file config_steps.cpp
 *
 * The configuration sequence: what's set up from the configuration, in dependency order. Startup and
 * burn both run through this list, see config_sequence.h.
 *
 * Everything a burn reconfigures is listed here, the engine modules' configuration hooks included (the
 * "modules" step).
 */

#include "pch.h"

#include "config_steps.h"
#include "hardware.h"
#include "init.h"
#include "can_hw.h"
#include "can_vss.h"
#include "can_imu.h"
#include "software_knock.h"
#include "alternator_controller.h"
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

static void startBoard(bool /*isStartup*/) {
	boardOnConfigurationChange();
}

static void stopModules() {
	engine->engineModules.apply_all([](auto& m) { m.onConfigurationStop(); });
}

static void startModules(bool /*isStartup*/) {
	engine->engineModules.apply_all([](auto& m) { m.onConfigurationChange(); });
}

static constexpr ConfigStep configSteps[] = {
		// Hardware phase: initHardware()

		// First, so that it stops after and starts before everything that drives one of these pins
		{"output pins", BootPhase::Hardware, stopOutputPins, startOutputPins},

		// Board-specific outputs that condition inputs (alphax pull-ups and pull-downs), before the inputs start
		{"board", BootPhase::Hardware, nullptr, startBoard},

#if EFI_EMULATE_POSITION_SENSORS
		{"trigger emulator", BootPhase::Hardware, stopTriggerEmulator, startTriggerEmulator},
#endif // EFI_EMULATE_POSITION_SENSORS

		{"pedal switches", BootPhase::Hardware, stopPedalPins, startPedalPins},
		{"clutch switches", BootPhase::Hardware, stopClutchPins, startClutchPins},

#if EFI_ENGINE_CONTROL
		// Before the trigger inputs, so the decoder has its shape before the first tooth
		{"trigger shape and cylinder layout", BootPhase::Hardware, nullptr, startEngineLayout},
#endif // EFI_ENGINE_CONTROL

#if EFI_SHAFT_POSITION_INPUT
		{"trigger inputs", BootPhase::Hardware, stopTriggerInputs, startTriggerInputs},
#endif // EFI_SHAFT_POSITION_INPUT

#if EFI_SOFTWARE_KNOCK
		{"software knock", BootPhase::Hardware, nullptr, startSoftwareKnock},
#endif // EFI_SOFTWARE_KNOCK

#if EFI_CAN_SUPPORT
		{"CAN", BootPhase::Hardware, stopCan, startCan},
		// Registers vehicle speed like the wired VSS in "sensors" does. Being earlier in the list, it stops
		// after and starts before the sensors, so either can hand vehicle speed to the other in one burn.
		{"CAN VSS", BootPhase::Hardware, stopCanVss, startCanVss},
		{"CAN IMU", BootPhase::Hardware, stopCanImu, startCanImu},
#endif // EFI_CAN_SUPPORT

		// Controller phase: commonInitEngineController()
		{"sensors", BootPhase::Controller, stopConfiguredSensors, startConfiguredSensors},
		// Follows the MAP sensor's input
		{"fast ADC channels", BootPhase::Controller, nullptr, startFastAdcChannels},

		{"GPPWM", BootPhase::Controller, stopGpPwm, startGpPwm},

#if EFI_ALTERNATOR_CONTROL
		{"alternator output", BootPhase::Controller, stopAlternatorOutput, startAlternatorOutput},
#endif // EFI_ALTERNATOR_CONTROL

#if EFI_ENGINE_CONTROL
		{"boost control", BootPhase::Controller, stopBoostControl, startBoostControl},
#endif

#if EFI_VVT_PID
		{"VVT outputs", BootPhase::Controller, stopVvtOutputs, startVvtOutputs},
#endif

// The idle valve hardware doesn't exist in unit tests
#if EFI_IDLE_CONTROL && !EFI_UNIT_TEST
		{"idle hardware", BootPhase::Controller, stopIdleHardware, startIdleHardware},
#endif

		{"start/stop button", BootPhase::Controller, nullptr, startStartStopButton},

		// The buttons are set up by their own init() at startup (the start/stop button above, initSensors()); a burn
		// moves them to their new pins
		{"button inputs", BootPhase::Controller, stopButtonInputs, startButtonInputs},

// Late phase: the end of commonInitEngineController()

#if EFI_ELECTRONIC_THROTTLE_BODY
		// After the sensors: a throttle without its pedal or TPS registered releases its motor
		{"electronic throttle", BootPhase::Late, nullptr, startElectronicThrottle},
#endif // EFI_ELECTRONIC_THROTTLE_BODY

		// The engine modules' configuration hooks (engine_module.h). Last, so they see everything else set up for
		// the new configuration, and their stops run first.
		{"modules", BootPhase::Late, stopModules, startModules},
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

static bool startupFinished = false;

void configStepsBoot(BootPhase phase) {
	sequence.boot(phase);
}

void configStepsStartupFinished() {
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

void configStepsBeginChange() {
	sequence.beginChange();
}

void configStepsFinishChange() {
	sequence.finishChange();
}
