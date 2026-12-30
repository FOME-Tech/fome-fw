/**
 * @file    bench_test.h
 * @brief	Utility methods related to bench testing.
 *
 * todo: rename this file
 *
 * @date Sep 8, 2013
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

void initBenchTest();

bool isRunningBenchTest();

// True while a bench test is driving this output, so its normal control must leave it alone
bool isBenchTesting(const OutputPin& pin);

// Stops the running test, turning its output off
void cancelBenchTest();

// Runs the requested test, if any, and returns once it's done. For the bench test thread.
void runPendingBenchTest();

void fanBench();
void fan2Bench();
void fuelPumpBench();
void acRelayBench();
void milBench();
void starterRelayBench();

void executeTSCommand(uint16_t subsystem, uint16_t index);
