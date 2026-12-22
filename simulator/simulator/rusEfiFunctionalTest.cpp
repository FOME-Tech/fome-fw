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
#include "memstreams.h"
#include <chprintf.h>
#include "rusefi_lua.h"
#include "can_hw.h"
#include "config_steps.h"
#include "flash_main.h"

#define DEFAULT_SIM_RPM 1200
#define DEFAULT_SNIFFER_THR 2500

static void assertString(const char* actual, const char* expected) {
	if (strcmp(actual, expected) != 0) {
		printf("assertString FAILED\n");
		firmwareError("chprintf test: got %s while %s", actual, expected);
	}
}

static void runChprintfTest() {
	static MemoryStream ts;
	static char testBuffer[200];
	msObjectInit(&ts, (uint8_t*)testBuffer, sizeof(testBuffer), 0);

	ts.eos = 0; // reset
	chprintf((BaseSequentialStream*)&ts, "%.2f - %.2f", NAN, NAN);
	ts.buffer[ts.eos] = 0;
	assertString(testBuffer, "NaN - NaN");

	// it's a very, very long and mostly forgotten story how this became our %.2f precision format
	ts.eos = 0; // reset
	chprintf((BaseSequentialStream*)&ts, "%.2f/%.4f/%.4f", 0.239f, 239.932, 0.1234);
	ts.buffer[ts.eos] = 0;

	assertString(testBuffer, "0.23/239.9320/0.1234");

	{
		LoggingWithStorage testLogging("test");
		testLogging.appendFloat(1.23, 5);
		testLogging.appendFloat(1.234, 2);
		assertString(testLogging.m_buffer, "1.230001.23");
	}

	{
		LoggingWithStorage testLogging("test");
		testLogging.appendFloat(-1.23, 5);
		assertString(testLogging.m_buffer, "-1.23000");
	}
	{
		LoggingWithStorage testLogging("test");
		testLogging.appendPrintf("a%.2fb%fc", -1.2, -3.4);
		assertString(testLogging.m_buffer, "a-1.20b-3.400000095c");
	}
}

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

		runChprintfTest();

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
static bool didInitCan = false;
CANDriver* detectCanDevice(brain_pin_e pinRx, brain_pin_e pinTx) {
	if (didInitCan) {
		return nullptr;
	}

	didInitCan = true;
	return &CAND1;
}
#endif // HAL_USE_CAN

void setBoardConfigOverrides() {}

void initBoardSensors() {
	// Simulator gets battery voltage so it detects ignition-on
	Sensor::setMockValue(SensorType::BatteryVoltage, 14);
}
