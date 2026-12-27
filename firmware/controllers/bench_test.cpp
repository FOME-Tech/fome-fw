/**
 * @file    bench_test.cpp
 * @brief	Utility methods related to bench testing.
 *
 *
 * @date Sep 8, 2013
 * @author Andrey Belomutskiy, (c) 2012-2020
 *
 * This file is part of rusEfi - see http://rusefi.com
 *
 * rusEfi is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License as published by the Free Software Foundation; either
 * version 3 of the License, or (at your option) any later version.
 *
 * rusEfi is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <http://www.gnu.org/licenses/>.
 */

#include "pch.h"

#if EFI_ENGINE_CONTROL

#include "flash_main.h"
#include "bench_test.h"
#include "main_trigger_callback.h"
#include "periodic_thread_controller.h"
#include "electronic_throttle.h"
#include "malfunction_central.h"
#include "trigger_emulator_algo.h"
#include "microsecond_timer.h"

#if EFI_WIDEBAND_FIRMWARE_UPDATE
#include "rusefi_wideband.h"
#endif // EFI_WIDEBAND_FIRMWARE_UPDATE

#if EFI_PROD_CODE
#include "rusefi.h"
#include "mpu_util.h"
#endif /* EFI_PROD_CODE */

#if (BOARD_TLE8888_COUNT > 0)
#include "gpio/tle8888.h"
#endif // BOARD_TLE8888_COUNT

struct BenchParams {
	OutputPin* Pin = nullptr;
	float OnTimeMs = 0;
	float OffTimeMs = 0;
	size_t Count = 1;
	// Don't start unless the engine is stopped, and stop once it's running
	bool OnlyEngineStopped = false;
};

// The test waiting for the bench thread to run it
static BenchParams pendingBench;
static bool isBenchTestPending = false;

// The output being tested, null when no test is running
static OutputPin* benchPin = nullptr;
static bool isBenchStopRequested = false;

bool isRunningBenchTest() {
	return benchPin != nullptr;
}

bool isBenchTesting(const OutputPin& pin) {
	return benchPin == &pin;
}

static void benchOn(OutputPin* output) {
	output->setValue(true);
}

static void benchOff(OutputPin* output) {
#if EFI_PROD_CODE && (BOARD_EXT_GPIOCHIPS > 0)
	static char pin_error[64];

	brain_pin_diag_e diag = output->getDiag();
	if (diag == PIN_INVALID) {
		efiPrintf("No Diag on this pin");
	} else {
		pinDiag2string(pin_error, sizeof(pin_error), diag);
		efiPrintf("Diag says %s", pin_error);
	}
#endif // EFI_PROD_CODE
	output->setValue(false);
}

static bool shouldStopBench(const BenchParams& params) {
	return isBenchStopRequested || (params.OnlyEngineStopped && engine->rpmCalculator.isRunning());
}

static void runBench(const BenchParams& params) {
	int onTimeUs = MS2US(std::max(0.1f, params.OnTimeMs));
	int offTimeUs = MS2US(std::max(0.1f, params.OffTimeMs));

	if (onTimeUs > TOO_FAR_INTO_FUTURE_US) {
		firmwareError(ObdCode::CUSTOM_ERR_BENCH_PARAM, "onTime above limit %dus", TOO_FAR_INTO_FUTURE_US);
		return;
	}

	if (params.OnlyEngineStopped && !engine->rpmCalculator.isStopped()) {
		efiPrintf("Bench test skipped: stop the engine first");
		return;
	}

	efiPrintf("Running bench: ON_TIME=%d us OFF_TIME=%d us Counter=%d", onTimeUs, offTimeUs, params.Count);
	efiPrintf("output on %s", hwPortname(params.Pin->m_brainPin));

	// Not from the pool, so that the pulse can be cancelled
	static scheduling_s onEvent;
	static scheduling_s offEvent;

	for (size_t i = 0; !shouldStopBench(params) && i < params.Count; i++) {
		engine->outputChannels.testBenchIter = i;
		// start in a short time so the scheduler can precisely schedule the start event
		efitick_t startTime = getTimeNowNt() + US2NT(50);
		efitick_t endTime = startTime + US2NT(onTimeUs);
		efitick_t nextTime = endTime + US2NT(offTimeUs);

		// Schedule "off" first: an output turned on with nothing to turn it off would stay on
		if (!engine->scheduler.schedule("bench", &offEvent, endTime, {benchOff, params.Pin})) {
			break;
		}
		engine->scheduler.schedule("bench", &onEvent, startTime, {benchOn, params.Pin});

		// Wait for the pulse and the gap after it, checking often whether to stop early
		while (true) {
			efitick_t remaining = nextTime - getTimeNowNt();
			if (remaining <= 0) {
				break;
			}

			if (shouldStopBench(params)) {
				engine->scheduler.cancel(&onEvent);
				engine->scheduler.cancel(&offEvent);
				benchOff(params.Pin);
				break;
			}

			// Round up, so the last wait doesn't end just short
			chThdSleepMicroseconds(std::min<int>(NT2US(remaining) + 1, MS2US(10)));
		}
	}
	/* last */
	engine->outputChannels.testBenchIter++;

	efiPrintf("Done!");
}

void runPendingBenchTest() {
	BenchParams params;

	{
		// A button press can replace the pending test at any time
		chibios_rt::CriticalSectionLocker csl;

		if (!isBenchTestPending) {
			return;
		}

		isBenchTestPending = false;
		isBenchStopRequested = false;
		params = pendingBench;
		benchPin = params.Pin;
	}

	runBench(params);

	benchPin = nullptr;
}

static int8_t widebandUpdatePendingIndex = -1;

static chibios_rt::CounterSemaphore benchSemaphore(0);

static void startBench(const BenchParams& params) {
	{
		chibios_rt::CriticalSectionLocker csl;
		pendingBench = params;
		isBenchTestPending = true;
	}

	// let's signal bench thread to wake up
	benchSemaphore.signal();
}

static void pinbench(float ontime, float offtime, size_t iterations, OutputPin& pin) {
	startBench({&pin, ontime, offtime, iterations});
}

void cancelBenchTest() {
	chibios_rt::CriticalSectionLocker csl;
	isBenchTestPending = false;
	isBenchStopRequested = true;
}

/*==========================================================================*/

static void doRunFuelInjBench(size_t humanIndex, float onTime, float offTime, int count) {
	if (humanIndex < 1 || humanIndex > engine->engineState.cylinderCount) {
		efiPrintf("Invalid index: %d", humanIndex);
		return;
	}
	pinbench(onTime, offTime, count, enginePins.injectors[humanIndex - 1]);
}

static void doRunSparkBench(size_t humanIndex, float onTime, float offTime, int count) {
	if (humanIndex < 1 || humanIndex > engine->engineState.cylinderCount) {
		efiPrintf("Invalid index: %d", humanIndex);
		return;
	}
	pinbench(onTime, offTime, count, enginePins.coils[humanIndex - 1]);
}

static void doRunBenchTestLuaOutput(size_t humanIndex, float onTime, float offTime, int count) {
	if (humanIndex < 1 || humanIndex > LUA_PWM_COUNT) {
		efiPrintf("Invalid index: %d", humanIndex);
		return;
	}
	pinbench(onTime, offTime, count, enginePins.luaOutputPins[humanIndex - 1]);
}

/**
 * cylinder #2, 5ms ON, 1000ms OFF, repeat 3 times
 * fuelInjBenchExt 2 5 1000 3
 */
static void fuelInjBenchExt(float humanIndex, float onTime, float offTime, float count) {
	doRunFuelInjBench((int)humanIndex, onTime, offTime, (int)count);
}

/**
 * fuelbench 5 1000 2
 */
static void fuelInjBench(float onTime, float offTime, float count) {
	fuelInjBenchExt(1, onTime, offTime, count);
}

/**
 * sparkbench2 1 5 1000 2
 */
static void sparkBenchExt(float humanIndex, float onTime, float offTime, float count) {
	doRunSparkBench((int)humanIndex, onTime, offTime, (int)count);
}

/**
 * sparkbench 5 400 2
 * 5 ms ON, 400 ms OFF, two times
 */
static void sparkBench(float onTime, float offTime, float count) {
	sparkBenchExt(1, onTime, offTime, count);
}

/**
 * channel #1, 5ms ON, 1000ms OFF, repeat 3 times
 * fsiobench2 1 5 1000 3
 */
static void luaOutBench2(float humanIndex, float onTime, float offTime, float count) {
	doRunBenchTestLuaOutput((int)humanIndex, onTime, offTime, (int)count);
}

void fanBench() {
	engine->module<FanControl1>()->benchTest();
}

void fan2Bench() {
	engine->module<FanControl2>()->benchTest();
}

/**
 * we are blinking for 16 seconds so that one can click the button and walk around to see the light blinking
 */
void milBench() {
	pinbench(500.0, 500.0, 16, enginePins.checkEnginePin);
}

void starterRelayBench() {
	startBench({&enginePins.starterControl, 6000, 100, 1, /*OnlyEngineStopped*/ true});
}

static void fuelPumpBenchExt(float durationMs) {
	pinbench(durationMs, 100.0, 1.0, enginePins.fuelPumpRelay);
}

void acRelayBench() {
	startBench({&enginePins.acRelay, 3000, 100, 1, /*OnlyEngineStopped*/ true});
}

static void mainRelayBench() {
	engine->module<MainRelayController>()->benchTest();
}

static void hpfpValveBench() {
	pinbench(20.0, engineConfiguration->benchTestOffTime, engineConfiguration->benchTestCount, enginePins.hpfpValve);
}

void fuelPumpBench() {
	fuelPumpBenchExt(3000.0);
}

class BenchController : public ThreadController<768> {
public:
	BenchController()
		: ThreadController("BenchTest", PRIO_BENCH_TEST) {}

private:
	void ThreadTask() override {
		while (true) {
			benchSemaphore.wait();

			runPendingBenchTest();

			if (widebandUpdatePendingIndex >= 0) {
#if EFI_WIDEBAND_FIRMWARE_UPDATE && EFI_CAN_SUPPORT
				updateWidebandFirmware(widebandUpdatePendingIndex);
#endif
				widebandUpdatePendingIndex = -1;
			}
		}
	}
};

static BenchController instance;

static void handleBenchCategory(uint16_t index) {
	switch (index) {
		case BENCH_MAIN_RELAY:
			mainRelayBench();
			return;
		case BENCH_HPFP_VALVE:
			hpfpValveBench();
			return;
		case BENCH_STARTER_ENABLE_RELAY:
			starterRelayBench();
			return;
		case BENCH_CHECK_ENGINE_LIGHT:
			// cmd_test_check_engine_light
			milBench();
			return;
		case BENCH_AC_COMPRESSOR_RELAY:
			acRelayBench();
			return;
		case BENCH_FAN_RELAY:
			fanBench();
			return;
		case BENCH_IDLE_VALVE:
			// cmd_test_idle_valve
#if EFI_IDLE_CONTROL
			startIdleBench();
#endif /* EFI_IDLE_CONTROL */
			return;
		case BENCH_FAN_RELAY_2:
			fan2Bench();
			return;
		case BENCH_CANCEL:
			cancelBenchTest();
			return;
		case BENCH_FUEL_PUMP_ON:
			engine->module<FuelPumpController>()->forcePumpState(true);
			return;
		case BENCH_FUEL_PUMP_OFF:
			engine->module<FuelPumpController>()->forcePumpState(false);
			return;
#if EFI_VVT_PID
		case BENCH_VVT_1_TARGET_BUMP:
			engine->module<VvtController1>()->setTargetOffset(engineConfiguration->vvtBumpAmount);
			return;
		case BENCH_VVT_2_TARGET_BUMP:
			engine->module<VvtController2>()->setTargetOffset(engineConfiguration->vvtBumpAmount);
			return;
		case BENCH_VVT_3_TARGET_BUMP:
			engine->module<VvtController3>()->setTargetOffset(engineConfiguration->vvtBumpAmount);
			return;
		case BENCH_VVT_4_TARGET_BUMP:
			engine->module<VvtController4>()->setTargetOffset(engineConfiguration->vvtBumpAmount);
			return;
#endif // EFI_VVT_PID
		default:
			firmwareError("Unexpected bench function %d", index);
	}
}

static void handleCommandX14(uint16_t index) {
	switch (index) {
		case COMMAND_X14_GRAB_PEDAL_UP:
			grabPedalIsUp();
			return;
		case COMMAND_X14_GRAB_PEDAL_DOWN:
			grabPedalIsWideOpen();
			return;
		case COMMAND_X14_RESET_TLE8888:
#if (BOARD_TLE8888_COUNT > 0)
			tle8888_req_init();
#endif
			return;
		case COMMAND_X14_WRITE_CONFIG:
			// cmd_write_config
#if EFI_INTERNAL_FLASH
			writeToFlashNow();
#endif /* EFI_INTERNAL_FLASH */
			return;
#if EFI_EMULATE_POSITION_SENSORS
		case COMMAND_X14_ENABLE_SELF_STIM:
			enableTriggerStimulator();
			return;
		case COMMAND_X14_DISABLE_SELF_STIM:
			disableTriggerStimulator();
			return;
		case COMMAND_X14_ENABLE_EXTERNAL_STIM:
			enableExternalTriggerStimulator();
			return;
#endif // EFI_EMULATE_POSITION_SENSORS
#if EFI_ELECTRONIC_THROTTLE_BODY
		case COMMAND_X14_ETB_AUTO_CALIBRATE:
			etbAutocal(0);
			return;
		case COMMAND_X14_ETB2_AUTO_CALIBRATE:
			etbAutocal(1);
			return;
		case COMMAND_X14_ETB_AUTOTUNE:
			engine->etbAutoTune = true;
			return;
		case COMMAND_X14_ETB_AUTOTUNE_STOP:
			engine->etbAutoTune = false;
#if EFI_TUNER_STUDIO
			engine->outputChannels.calibrationMode = (uint8_t)TsCalMode::None;
#endif // EFI_TUNER_STUDIO
			return;
		case COMMAND_X14_ETB_DISABLE_JAM_DETECT:
			engine->etbIgnoreJamProtection = true;
			return;
#endif // EFI_ELECTRONIC_THROTTLE_BODY
		case COMMAND_X14_WIDEBAND_UPDATE_0:
			widebandUpdatePendingIndex = 0;
			benchSemaphore.signal();
			return;
		case COMMAND_X14_WIDEBAND_UPDATE_1:
			widebandUpdatePendingIndex = 1;
			benchSemaphore.signal();
			return;
		case COMMAND_X14_WIDEBAND_UPDATE_2:
			widebandUpdatePendingIndex = 2;
			benchSemaphore.signal();
			return;
		case COMMAND_X14_WIDEBAND_UPDATE_3:
			widebandUpdatePendingIndex = 3;
			benchSemaphore.signal();
			return;
		case COMMAND_X14_BURN_WITHOUT_FLASH:
#if EFI_PROD_CODE
			extern bool burnWithoutFlash;
			burnWithoutFlash = true;
#endif // EFI_PROD_CODE
			return;
#if EFI_SHAFT_POSITION_INPUT
		case COMMAND_X14_FORCE_RESYNC:
			engine->triggerCentral.syncAndReport(2, 1);
			return;
#endif // EFI_SHAFT_POSITION_INPUT
		case COMMAND_X14_SPLIT_INJ:
			engine->engineState.requestSplitInjection ^= true;
			return;
		default:
			firmwareError("Unexpected bench x14 %d", index);
	}
}

extern bool rebootForPresetPending;

static void fatalErrorForPresetApply() {
	rebootForPresetPending = true;
	firmwareError(
			ObdCode::OBD_PCM_Processor_Fault,
			"\n\nTo complete preset apply:\n"
			"   1. Close TunerStudio\n"
			"   2. Power cycle ECU\n"
			"   3. Open TunerStudio and reconnect\n\n");
}

void executeTSCommand(uint16_t subsystem, uint16_t index) {
	efiPrintf("IO test subsystem=%d index=%d", subsystem, index);

	bool running = !engine->rpmCalculator.isStopped();

	switch (subsystem) {
		case TS_CLEAR_WARNINGS:
			clearWarnings();
			break;

		case TS_IGNITION_CATEGORY:
			if (!running) {
				doRunSparkBench(
						index,
						engineConfiguration->ignTestOnTime,
						engineConfiguration->ignTestOffTime,
						engineConfiguration->ignTestCount);
			}
			break;

		case TS_INJECTOR_CATEGORY:
			if (!running) {
				doRunFuelInjBench(
						index,
						engineConfiguration->benchTestOnTime,
						engineConfiguration->benchTestOffTime,
						engineConfiguration->benchTestCount);
			}
			break;

		case TS_X14:
			handleCommandX14(index);
			break;
#if EFI_WIDEBAND_FIRMWARE_UPDATE && EFI_CAN_SUPPORT
		case TS_WIDEBAND:
			setWidebandOffset(index);
			break;
#endif // EFI_WIDEBAND_FIRMWARE_UPDATE && EFI_CAN_SUPPORT
		case TS_BENCH_CATEGORY:
			handleBenchCategory(index);
			break;

		case TS_SET_ENGINE_TYPE:
			fatalErrorForPresetApply();
			setEngineType(index);
			break;

		case TS_SET_DEFAULT_ENGINE:
			fatalErrorForPresetApply();
			setEngineType(engine_type_e::DEFAULT_ENGINE_TYPE);
			break;

		case 0x79:
			scheduleStopEngine();
			break;

		case 0xba:
#if EFI_PROD_CODE
			jump_to_bootloader();
#endif /* EFI_PROD_CODE */
			break;

		case 0xbb:
#if EFI_PROD_CODE
			rebootNow();
#endif /* EFI_PROD_CODE */
			break;

#if EFI_USE_OPENBLT
		case 0xbc:
			/* Jump to OpenBLT if present */
			jump_to_openblt();
			break;
#endif

		default:
			firmwareError("Unexpected bench subsystem %d %d", subsystem, index);
	}
}

void initBenchTest() {
	addConsoleAction("fuelpumpbench", fuelPumpBench);
	addConsoleActionF("fuelpumpbench2", fuelPumpBenchExt);

	addConsoleActionFFF(CMD_FUEL_BENCH, fuelInjBench);
	addConsoleActionFFFF("fuelbench2", fuelInjBenchExt);

	addConsoleActionFFF(CMD_SPARK_BENCH, sparkBench);
	addConsoleActionFFFF("sparkbench2", sparkBenchExt);

	addConsoleAction(CMD_AC_RELAY_BENCH, acRelayBench);

	addConsoleAction(CMD_FAN_BENCH, fanBench);
	addConsoleAction(CMD_FAN2_BENCH, fan2Bench);

	addConsoleAction("mainrelaybench", mainRelayBench);

#if EFI_WIDEBAND_FIRMWARE_UPDATE && EFI_CAN_SUPPORT
	addConsoleActionI("update_wideband", [](int index) {
		widebandUpdatePendingIndex = index;
		benchSemaphore.signal();
	});
	addConsoleActionI("set_wideband_index", [](int index) { setWidebandOffset(index); });
#endif // EFI_WIDEBAND_FIRMWARE_UPDATE && EFI_CAN_SUPPORT

	addConsoleAction(CMD_STARTER_BENCH, starterRelayBench);
	addConsoleAction(CMD_MIL_BENCH, milBench);
	addConsoleAction(CMD_HPFP_BENCH, hpfpValveBench);

	addConsoleActionFFFF("luabench2", luaOutBench2);
	instance.startThread();
}

#endif // EFI_ENGINE_CONTROL
