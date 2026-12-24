/*
 * @file	trigger_central.h
 *
 * @date Feb 23, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

#include "rusefi_enums.h"
#include "trigger_decoder.h"
#include "instant_rpm_calculator.h"
#include "trigger_central_generated.h"
#include "efi_timer.h"
#include "pin_repository.h"
#include "local_version_holder.h"
#include "cyclic_buffer.h"
#include "engine_phase_angle.h"

#define MAP_CAM_BUFFER 64

#ifndef RPM_LOW_THRESHOLD
// no idea what is the best value, 25 is as good as any other guess
#define RPM_LOW_THRESHOLD 25
#endif

class Engine;
typedef void (*ShaftPositionListener)(TriggerEvent signal, uint32_t index, efitick_t edgeTimestamp);

/**
 * Maybe merge TriggerCentral and TriggerState classes into one class?
 * Probably not: we have an instance of TriggerState which is used for trigger initialization,
 * also composition probably better than inheritance here
 */
class TriggerCentral final : public trigger_central_s {
public:
	TriggerCentral();
	angle_t syncAndReport(int divider, int remainder);
	void handleShaftSignal(TriggerEvent signal, efitick_t timestamp);
	void resetCounters();
	void updateWaveform();

	InstantRpmCalculator instantRpm;

	void prepareTriggerShape() {
		// The next tooth can't be predicted from the old shape. If the engine is turning, it's still turning, so
		// carry on counting by the time that passes, the same as when decoding is lost.
		m_hasRotationReference = false;

#if EFI_ENGINE_CONTROL && EFI_SHAFT_POSITION_INPUT
		if (triggerShape.shapeDefinitionError) {
			// Nothing to do here if there's a problem with the trigger shape
			return;
		}

		triggerFormDetails.prepareEventAngles(&triggerShape);
#endif
	}

	// this is useful at least for real hardware integration testing - maybe a proper solution would be to simply
	// GND input pins instead of leaving them floating
	bool hwTriggerInputEnabled = true;

	// Whether each recent primary sync point (reached while synchronized) had the wrong number of teeth
	// since the last one. Only the last 6 are ever looked at, see isTriggerDecoderError()
	cyclic_buffer<uint8_t, 6> triggerErrorDetection;

	/**
	 * See also triggerSimulatorRpm
	 */
	bool directSelfStimulation = false;

	PrimaryTriggerConfiguration primaryTriggerConfiguration;
#if CAMS_PER_BANK == 1
	VvtTriggerConfiguration vvtTriggerConfiguration[CAMS_PER_BANK] = {{"VVT1 ", 0}};
#else
	VvtTriggerConfiguration vvtTriggerConfiguration[CAMS_PER_BANK] = {{"VVT1 ", 0}, {"VVT2 ", 1}};
#endif

	LocalVersionHolder triggerVersion;

	/**
	 * By the way:
	 * 'cranking' means engine is not stopped and the rpm are below crankingRpm
	 * 'running' means RPM are above crankingRpm
	 * 'spinning' means the engine is not stopped
	 */
	// todo: combine with other RpmCalculator fields?
	/**
	 * this is set to true each time we register a trigger tooth signal
	 */
	bool isSpinningJustForWatchdog = false;

	angle_t mapCamPrevToothAngle = -1;
	float mapCamPrevCycleValue = 0;

	/**
	 * value of 'triggerShape.getLength()'
	 * pre-calculating this value is a performance optimization
	 */
	uint32_t engineCycleEventCount = 0;
	/**
	 * true if a recent configuration change has changed any of the trigger settings which
	 * we have not adjusted for yet
	 */
	bool triggerConfigChangedOnLastConfigurationChange = false;

	bool checkIfTriggerConfigChanged();
#if EFI_UNIT_TEST
	bool isTriggerConfigChanged();
#endif // EFI_UNIT_TEST

	bool isTriggerDecoderError();

	expected<TrgPhase> getCurrentEnginePhase(efitick_t nowNt) const;

	float getSecondsSinceTriggerEvent(efitick_t nowNt) const {
		return m_lastEventTimer.getElapsedSeconds(nowNt);
	}

	bool engineMovedRecently(efitick_t nowNt) const {
		constexpr float oneRevolutionLimitInSeconds = 60.0 / RPM_LOW_THRESHOLD;
		auto maxAverageToothTime = oneRevolutionLimitInSeconds / triggerShape.getSize();

		// Some triggers may have long gaps (with many teeth), don't count that as stopped!
		auto maxAllowedGap = maxAverageToothTime * 10;

		// Clamp between 0.1 seconds ("instant" for a human) and worst case of one engine cycle on low tooth count wheel
		maxAllowedGap = std::clamp(maxAllowedGap, 0.1f, oneRevolutionLimitInSeconds);

		return getSecondsSinceTriggerEvent(nowNt) < maxAllowedGap;
	}

	bool engineMovedRecently() const {
		return engineMovedRecently(getTimeNowNt());
	}

	expected<angle_t> getVVTPosition(uint8_t bankIndex, uint8_t camIndex);

#if EFI_UNIT_TEST
	// latest VVT event position (could be not synchronization event)
	angle_t currentVVTEventPosition[BANKS_COUNT][CAMS_PER_BANK];
#endif // EFI_UNIT_TEST

	// synchronization event position
	struct VvtPos {
		angle_t angle;
		// How fast the cam moved between the last two measurements, deg/sec. Zero
		// if there's no recent previous measurement to compare against.
		float rate;
		Timer t;

		void update(angle_t newAngle, efitick_t nowNt);
		void invalidate();
	};
	VvtPos vvtPosition[BANKS_COUNT][CAMS_PER_BANK];

#if EFI_SHAFT_POSITION_INPUT
	PrimaryTriggerDecoder triggerState;
#endif // EFI_SHAFT_POSITION_INPUT

	PrimaryTriggerWaveform triggerShape;

	VvtTriggerDecoder vvtState[BANKS_COUNT][CAMS_PER_BANK] = {
			{"VVT B1 Int",
#if CAMS_PER_BANK >= 2
			 "VVT B1 Exh"
#endif
			},
#if BANKS_COUNT >= 2
			{"VVT B2 Int",
#if CAMS_PER_BANK >= 2
			 "VVT B1 Exh"
#endif
			}
#endif
	};

	CamTriggerWaveform vvtShape[CAMS_PER_BANK];

	TriggerFormDetails triggerFormDetails;

	// Keep track of the last time we got a valid trigger event
	Timer m_lastEventTimer;

	// Number of teeth skipped during startup (see triggerSkipPulses)
	size_t m_skipTeethCount = 0;

	/**
	 * this is based on engineSnifferRpmThreshold settings and current RPM
	 */
	bool isEngineSnifferEnabled = false;

	// Convert from trigger phase space to engine phase space
	EngPhase toEngPhase(const TrgPhase& trgPhase) const;
	TrgPhase toTrgPhase(const EngPhase& engPhase) const;

	// Physical crank rotation, in rotationUnitsPerDegree, counted from the spacing between decoded teeth.
	// Unlike the engine phase, it doesn't jump when the phase is relabeled (the cam syncing or correcting
	// it). While decoding is lost, teeth can't be counted, so the first tooth after that adds an estimate
	// from the time that passed. The value itself means nothing: compare values with
	// rotationDegreesBetween().
	uint32_t getRotationCounter() const {
		return m_rotation;
	}

	// The engine stopped: the last counted tooth is no reference for the next one. The counter carries on
	// from where it was, as if from the first tooth.
	void resetRotationReference() {
		m_hasRotationReference = false;
		m_hasCountedTooth = false;
	}

private:
	// Advance the rotation counter for a decoded tooth, and notice the engine phase being relabeled
	void updateRotation(efitick_t timestamp, EngPhase currentPhase, EngPhase nextPhase);

	uint32_t m_rotation = 0;
	// Whether the previous decoded tooth is a valid reference for this one: false at start, after decoding
	// is lost and after the trigger shape changes
	bool m_hasRotationReference = false;
	// Degrees from the previous decoded tooth to the one after it, and the phase that one would have
	EngPhase m_predictedPhase;
	float m_predictedSpacing = 0;
	// When the last tooth was counted, and the speed then
	efitick_t m_lastCountedToothTime = 0;
	floatus_t m_lastCountedOneDegreeUs = NAN;
	bool m_hasCountedTooth = false;

	void decodeMapCam(efitick_t nowNt, EngPhase currentPhase);

	bool isToothExpectedNow(efitick_t timestamp);

	// Time since the last tooth
	Timer m_lastToothTimer;
	// Phase of the last tooth relative to the sync point
	TrgPhase m_lastToothPhaseFromSyncPoint;

	// At what engine phase do we expect the next tooth to arrive?
	// Used for checking whether your trigger pattern is correct.
	expected<TrgPhase> expectedNextPhase = unexpected;
};

void triggerInfo();
void hwHandleShaftSignal(int signalIndex, bool isRising, efitick_t timestamp);
void handleShaftSignal(int signalIndex, bool isRising, efitick_t timestamp);
void hwHandleVvtCamSignal(bool isRising, efitick_t timestamp, int index);

void validateTriggerInputs();

void initTriggerCentral();

#define SYMMETRICAL_CRANK_SENSOR_DIVIDER 4
#define SYMMETRICAL_THREE_TIMES_CRANK_SENSOR_DIVIDER 6
#define SYMMETRICAL_FIVE_TIMES_CRANK_SENSOR_DIVIDER 10
#define SYMMETRICAL_TWELVE_TIMES_CRANK_SENSOR_DIVIDER 24

TriggerCentral* getTriggerCentral();
int getCrankDivider(operation_mode_e operationMode);

constexpr bool isTriggerUpEvent(TriggerEvent event) {
	switch (event) {
		case TriggerEvent::PrimaryFalling:
		case TriggerEvent::SecondaryFalling:
			return false;
		case TriggerEvent::PrimaryRising:
		case TriggerEvent::SecondaryRising:
			return true;
	}

	return false;
}
