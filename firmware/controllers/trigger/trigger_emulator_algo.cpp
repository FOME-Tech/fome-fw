/**
 * @file trigger_emulator_algo.cpp
 *
 * This file is about producing real electrical signals which emulate trigger signal based on
 * a known TriggerWaveform.
 *
 * A newer implementation of pretty much the same thing is TriggerStimulatorHelper
 * todo: one emulator should be enough! another one should be eliminated
 *
 * @date Mar 3, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

int getPreviousIndex(const int currentIndex, const int size) {
	return (currentIndex + size - 1) % size;
}

bool needEvent(const int currentIndex, const MultiChannelStateSequence& mcss, int channelIndex) {
	int prevIndex = getPreviousIndex(currentIndex, mcss.phaseCount);
	bool previousValue = mcss.getChannelState(channelIndex, /*phaseIndex*/ prevIndex);
	bool currentValue = mcss.getChannelState(channelIndex, /*phaseIndex*/ currentIndex);

	return previousValue != currentValue;
}

#if EFI_EMULATE_POSITION_SENSORS

#include "trigger_emulator_algo.h"
#include "trigger_central.h"
#include "trigger_simulator.h"

TriggerEmulatorHelper::TriggerEmulatorHelper() {}

static OutputPin emulatorOutputs[PWM_PHASE_MAX_WAVE_PER_PWM];

void TriggerEmulatorHelper::handleEmulatorCallback(
		const MultiChannelStateSequence& multiChannelStateSequence, int stateIndex, efitick_t timestamp) {
	// todo: code duplication with TriggerStimulatorHelper::feedSimulatedEvent?
#if EFI_SHAFT_POSITION_INPUT
	for (size_t i = 0; i < PWM_PHASE_MAX_WAVE_PER_PWM; i++) {
		if (needEvent(stateIndex, multiChannelStateSequence, i)) {
			bool isRise = multiChannelStateSequence.getChannelState(/*phaseIndex*/ i, stateIndex);

			isRise ^= (i == 0 && engineConfiguration->invertPrimaryTriggerSignal);
			isRise ^= (i == 1 && engineConfiguration->invertSecondaryTriggerSignal);

			handleShaftSignal(i, isRise, timestamp);
		}
	}
#endif // EFI_SHAFT_POSITION_INPUT
}

/**
 * todo: why is this method NOT reciprocal to getCrankDivider?!
 * todo: oh this method has only one usage? there must me another very similar method!
 */
static float getRpmMultiplier(operation_mode_e mode) {
	switch (mode) {
		case FOUR_STROKE_SYMMETRICAL_CRANK_SENSOR:
		case FOUR_STROKE_THREE_TIMES_CRANK_SENSOR:
		case FOUR_STROKE_FIVE_TIMES_CRANK_SENSOR:
		case FOUR_STROKE_TWELVE_TIMES_CRANK_SENSOR:
		case FOUR_STROKE_CRANK_SENSOR:
		case FOUR_STROKE_CAM_SENSOR:
		case OM_NONE:
			return getCrankDivider(mode) / 2.0;
		case TWO_STROKE:
			// unit test coverage still runs if the value below is changed to '2' not a great sign!
			// but HW CI insists that we have '1' here
			return 1;
	};

	return 1;
}

static TriggerEmulatorHelper helper;
static bool hasStimPins = false;

/**
 * Plays the configured trigger pattern over and over, at the speed it's given.
 */
class TriggerPlayer {
public:
	// These are called from several threads, and the timer interrupt plays the pattern
	void start() {
		chibios_rt::CriticalSectionLocker csl;
		m_started = true;
		update();
	}

	void stop() {
		chibios_rt::CriticalSectionLocker csl;
		m_started = false;
		update();
	}

	bool isStarted() const {
		return m_started;
	}

	// 0 pauses. A different speed while playing applies from the next time through the pattern.
	void setRpm(int rpm) {
		chibios_rt::CriticalSectionLocker csl;
		m_rpm = rpm;
		update();
	}

private:
	void update() {
		bool shouldPlay = m_started && m_rpm > 0;
		if (shouldPlay == m_playing) {
			return;
		}
		m_playing = shouldPlay;

		if (shouldPlay) {
			beginCycle(getTimeNowNt());
			scheduleNextEdge();
		} else {
			engine->scheduler.cancel(&m_scheduling);
		}
	}

	static const TriggerWaveform& shape() {
		return engine->triggerCentral.triggerShape;
	}

	void beginCycle(efitick_t start) {
		// Where this pattern's wheel is, not where the settings say: they may have been edited but not burned yet
		float cyclesPerMinute = m_rpm * getRpmMultiplier(shape().getWheelOperationMode());

		m_cycleStart = start;
		m_periodNt = USF2NT(60 * US_PER_SECOND_F / cyclesPerMinute);
		m_index = 0;
	}

	efitick_t timeInCycle(float fraction) const {
		// 32 bits, as converting a float to 64 is slow. That's enough: a cycle is at most two minutes, at 1 RPM.
		return m_cycleStart + efidur_t{static_cast<uint32_t>(fraction * m_periodNt + 0.5f)};
	}

	void scheduleNextEdge() {
		efitick_t next;

		if (shape().wave.phaseCount == 0) {
			// Nothing to play. Look again later, in case there is by then.
			next = getTimeNowNt() + MS2NT(100);
		} else {
			m_edge = shape().wave.getSwitchTime(m_index);
			next = timeInCycle(m_edge);
		}

		engine->scheduler.schedule("trigger stimulator", &m_scheduling, next, {onEdge, this});
	}

	void playEdge() {
		const auto& wave = shape().wave;

		if (engine->triggerCentral.directSelfStimulation) {
			// Straight in to the decoder, with the time this edge was due instead of the time now. Interrupts that run
			// late would otherwise look like uneven teeth.
			helper.handleEmulatorCallback(wave, m_index, timeInCycle(m_edge));
		} else if (hasStimPins) {
			for (size_t i = 0; i < efi::size(emulatorOutputs); i++) {
				emulatorOutputs[i].setValue(wave.getChannelState(i, m_index));
			}
		}
	}

	static void onEdge(TriggerPlayer* player) {
		const auto& wave = shape().wave;

		if (player->m_index >= wave.phaseCount || wave.getSwitchTime(player->m_index) != player->m_edge) {
			// The edge we're here to play is gone, so this is a different pattern: start it from the beginning. A burn
			// can also rebuild the shape with the same pattern, and that carries on where it was.
			player->beginCycle(getTimeNowNt());
		} else {
			// If this edge is very late, the CPU stopped for a while, such as to write flash. Carry on from here, as if
			// the engine had stopped too, instead of playing everything that was missed all at once. The decoder sees
			// one long gap, and is right again after one more time through the pattern.
			efidur_t late = getTimeNowNt() - player->timeInCycle(player->m_edge);
			if (late > MS2NT(10)) {
				player->m_cycleStart += late;
			}

			player->playEdge();
			player->m_index++;

			if (player->m_index >= wave.phaseCount) {
				player->beginCycle(player->timeInCycle(1));
			}
		}

		player->scheduleNextEdge();
	}

	bool m_started = false;
	int m_rpm = 0;
	// Started and not paused, so there's always an event scheduled
	bool m_playing = false;

	// The time through the pattern that's being played
	efitick_t m_cycleStart;
	float m_periodNt = 0;

	// The next edge: which one, and how far through the pattern it was when it was scheduled
	int m_index = 0;
	float m_edge = 0;

	scheduling_s m_scheduling;
};

static TriggerPlayer player;

// The RPM the stimulator was last set to, by a burn, the console or Lua
static int appliedRpm = 0;

void setTriggerEmulatorRPM(int rpm) {
	// The setting can't hold just anything: it has 16 bits and no sign
	rpm = std::clamp(rpm, 0, 30000);

	engineConfiguration->triggerSimulatorRpm = rpm;
	appliedRpm = rpm;
	player.setRpm(rpm);
	engine->resetEngineSnifferIfInTestMode();

	efiPrintf("Emulating position sensor(s). RPM=%d", rpm);
}

static void startSimulatedTriggerSignal() {
	// No need to start more than once
	if (player.isStarted()) {
		return;
	}

	setTriggerEmulatorRPM(engineConfiguration->triggerSimulatorRpm);
	player.start();
}

void enableTriggerStimulator() {
	startSimulatedTriggerSignal();
	engine->triggerCentral.directSelfStimulation = true;
	incrementGlobalConfigurationVersion();
}

void enableExternalTriggerStimulator() {
	startSimulatedTriggerSignal();
	engine->triggerCentral.directSelfStimulation = false;
	incrementGlobalConfigurationVersion();
}

void disableTriggerStimulator() {
	engine->triggerCentral.directSelfStimulation = false;
	player.stop();
	incrementGlobalConfigurationVersion();
}

void initTriggerEmulator() {
	addConsoleActionI(CMD_RPM, setTriggerEmulatorRPM);
}

void startTriggerEmulator(bool isStartup) {
	hasStimPins = false;
	for (size_t i = 0; i < efi::size(emulatorOutputs); i++) {
		brain_pin_e pin = engineConfiguration->triggerSimulatorPins[i];

		// Only bother trying to set output pins if they're configured
		if (isBrainPinValid(pin)) {
			hasStimPins = true;
		}

		if (!emulatorOutputs[i].isConfiguredAs(pin, OM_DEFAULT)) {
			emulatorOutputs[i].initPin("Trigger emulator", pin);
		}
	}

	// At startup the stimulator isn't running: it takes the configured RPM when it starts
	int rpm = engineConfiguration->triggerSimulatorRpm;
	if (isStartup) {
		appliedRpm = rpm;
	} else if (rpm != appliedRpm) {
		setTriggerEmulatorRPM(rpm);
	}
}

void stopTriggerEmulator() {
	for (size_t i = 0; i < efi::size(emulatorOutputs); i++) {
		if (!emulatorOutputs[i].isConfiguredAs(engineConfiguration->triggerSimulatorPins[i], OM_DEFAULT)) {
			emulatorOutputs[i].deInit();
		}
	}
}

#if EFI_UNIT_TEST
const OutputPin& getTriggerEmulatorOutput(size_t index) {
	return emulatorOutputs[index];
}
#endif

#endif /* EFI_EMULATE_POSITION_SENSORS */
