/**
 * @file	rusEfiFunctionalTest.cpp
 *
 * @date Mar 1, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#include "boards.h"
#include "rusEfiFunctionalTest.h"
#include "console_io.h"
#include "eficonsole.h"
#include "trigger_central.h"
#include "datalogging.h"
#include "engine_sniffer.h"
#include "status_loop.h"
#include "trigger_emulator_algo.h"
#include "main_trigger_callback.h"
#include "bench_test.h"
#include "tunerstudio.h"
#include "sd_file_log.h"
#include "rusefi_lua.h"
#include "can_hw.h"
#include "config_steps.h"
#include "flash_main.h"

#define DEFAULT_SIM_RPM 1200
#define DEFAULT_SNIFFER_THR 2500

void rusEfiFunctionalTest(void) {
	printToConsole("Running rusEfi simulator version:");
	static char versionBuffer[20];
	itoa10(versionBuffer, (int)getRusEfiVersion());
	printToConsole(versionBuffer);

	engine->setConfig();

	{
		// Like the firmware: burns from the console and TunerStudio wait until startup has finished
		ConfigChangeLock lock;

		initializeConsole();

		initDataStructures();

		// todo: reduce code duplication with initEngineController

		initFlash();
		loadConfiguration();

#if HAL_USE_CAN
		// Set CAN device name
		CAND1.deviceName = "can0";
#endif // HAL_USE_CAN

		// There's no initHardware() here: start the hardware part of the configuration sequence (CAN, ...)
		// where the firmware does, before engine control
		configStepsBoot(BootPhase::Hardware);

		// Like the firmware: don't start engine control on a configuration that's obviously broken, and leave
		// startup unfinished, so burns are only saved
		bool configValid = validateConfig();
		if (configValid) {
			commonInitEngineController();
		}

		initTriggerCentral();

		initTriggerEmulator();

		startStatusThreads();

		startLoggingProcessor();

#if EFI_FILE_LOGGING
		initSdCardLogger();
#endif // EFI_FILE_LOGGING

		initMainLoop();

		setTriggerEmulatorRPM(DEFAULT_SIM_RPM);

		engineConfiguration->engineSnifferRpmThreshold = DEFAULT_SNIFFER_THR;

		void startSerialChannels();
		startSerialChannels();

		engineConfiguration->enableVerboseCanTx = true;

		if (configValid) {
			configStepsStartupFinished();
		}
	}

	// An ordinary burn, now that everything is running
	enableTriggerStimulator();

	startLua();

	extern bool main_loop_started;
	main_loop_started = true;
}

#if EFI_ENGINE_SNIFFER
extern WaveChart waveChart;
#endif // EFI_ENGINE_SNIFFER

void printPendingMessages(void) {
	updateDevConsoleState();

#if EFI_ENGINE_SNIFFER
	waveChart.publishIfFull();
#endif // EFI_ENGINE_SNIFFER
}

int isSerialOverTcpReady;

bool isCommandLineConsoleReady(void) {
	return isSerialOverTcpReady;
}

void onFatalError(const char* msg, const char* file, int line) {
	printf("onFatalError %s %s%d", msg, file, line);
	exit(-1);
}

void logMsg(const char* format, ...) {
	//	FILE * fp;
	//	fp = fopen ("simulator.log", "a");
	//
	//	va_list(args);
	//	va_start(args, format);
	//	vfprintf(fp, format, args);
	//
	//	fclose(fp);
}

#if HAL_USE_CAN
CANDriver* detectCanDevice(brain_pin_e /*pinRx*/, brain_pin_e /*pinTx*/) {
	// There's one device and no pins: it goes to whichever bus starts first, which is the primary one
	return CAND1.state == CAN_STOP ? &CAND1 : nullptr;
}
#endif // HAL_USE_CAN

void setBoardConfigOverrides() {}

void initBoardSensors() {
	// Simulator gets battery voltage so it detects ignition-on
	Sensor::setMockValue(SensorType::BatteryVoltage, 14);
}
