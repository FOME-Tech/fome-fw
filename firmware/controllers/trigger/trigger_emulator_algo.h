/**
 * @file trigger_emulator_algo.h
 *
 * @date Mar 3, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

class PwmConfig;
class MultiChannelStateSequence;

void initTriggerEmulator();

// The "trigger emulator" configuration step (config_steps.cpp): its output pins and RPM
void startTriggerEmulator(const engine_configuration_s* prev);
void stopTriggerEmulator(const engine_configuration_s* prev);

#if EFI_UNIT_TEST
const OutputPin& getTriggerEmulatorOutput(size_t index);
#endif
void setTriggerEmulatorRPM(int value);

// Start & stop trigger emulation
void enableTriggerStimulator();
void enableExternalTriggerStimulator();
void disableTriggerStimulator();

class TriggerEmulatorHelper {
public:
	TriggerEmulatorHelper();
	void handleEmulatorCallback(const MultiChannelStateSequence& mcss, int stateIndex);
};

int getPreviousIndex(const int currentIndex, const int size);
bool needEvent(const int currentIndex, const MultiChannelStateSequence& mcss, int channelIndex);
