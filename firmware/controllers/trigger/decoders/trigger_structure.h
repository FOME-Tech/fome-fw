/**
 * @file	trigger_structure.h
 *
 * rusEFI defines trigger shape programmatically in C code
 * For integration we have exportAllTriggers export
 *
 * @date Dec 22, 2013
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

#include <initializer_list>

#include "trigger_pattern.h"
#include "engine_configuration_generated_structures.h"
#include "engine_state.h"

// Maximum events in one revolution of the primary trigger wheel. The largest built-in pattern is 60-2 at 116
// events, and a custom toothed wheel tops out at 60 teeth (120 events).
#define PRIMARY_TRIGGER_MAX_EVENTS 128

// Maximum events in one engine cycle, which may be several revolutions of the wheel (see getLength()).
// The largest built-in pattern is Renix 66-2-2-2 at 252, and a 60 tooth custom wheel on the crank is 240.
#define TRIGGER_CYCLE_MAX_EVENTS (2 * PRIMARY_TRIGGER_MAX_EVENTS)

#define FOUR_STROKE_ENGINE_CYCLE 720

#define TRIGGER_GAP_DEVIATION 0.25f
#define TRIGGER_GAP_DEVIATION_LOW (1.0f - TRIGGER_GAP_DEVIATION)
#define TRIGGER_GAP_DEVIATION_HIGH (1.0f + TRIGGER_GAP_DEVIATION)

#define assertAngleRange(angle, msg, code)                                                                             \
	if (angle > 10000000 || angle < -10000000) {                                                                       \
		firmwareError(code, "angle range %s %d", msg, (int)angle);                                                     \
		angle = 0;                                                                                                     \
	}

// Shifts angle into the [0..720) range for four stroke and [0..360) for two stroke
inline void wrapAngle(angle_t& angle, const char* msg, ObdCode code) {
	if (std::isnan(angle)) {
		firmwareError(ObdCode::CUSTOM_ERR_ANGLE, "a NaN %s", msg);
		angle = 0;
	}

	assertAngleRange(angle, msg, code);
	float engineCycle = getEngineState()->engineCycle;

	while (angle < 0) {
		angle += engineCycle;
	}

	while (angle >= engineCycle) {
		angle -= engineCycle;
	}
}

// proper method avoids un-wrapped state of variables
inline angle_t wrapAngleMethod(angle_t param, const char* msg = "", ObdCode code = ObdCode::OBD_PCM_Processor_Fault) {
	wrapAngle(param, msg, code);
	return param;
}

class TriggerDecoderBase;
class TriggerFormDetails;
class TriggerConfiguration;

#include "sync_edge.h"

// see also TRIGGER_INPUT_PIN_COUNT
// todo: better names?
enum class TriggerWheel : uint8_t {
	T_PRIMARY = 0,
	T_SECONDARY = 1,
};

enum class TriggerEvent {
	PrimaryFalling = 0,
	PrimaryRising = 1,
	SecondaryFalling = 2,
	SecondaryRising = 3,
};

/**
 * @brief Trigger shape has all the fields needed to describe and decode trigger signal.
 * @see TriggerState for trigger decoder state which works based on this trigger shape model
 *
 * The per-event arrays are owned by TriggerWaveformWithCapacity, so that cam shapes can be smaller than
 * the primary trigger shape while every shape is still a TriggerWaveform.
 */
class TriggerWaveform {
protected:
	TriggerWaveform(
			float* switchTimesStorage, uint8_t* channelStatesStorage, bool* isRiseEventStorage, size_t capacity);

public:
	// The arrays live in the derived object, so a copy would point at someone else's
	TriggerWaveform(const TriggerWaveform&) = delete;
	TriggerWaveform& operator=(const TriggerWaveform&) = delete;

	// The most events this shape can hold
	size_t getCapacity() const {
		return m_capacity;
	}

	void initializeTriggerWaveform(operation_mode_e triggerOperationMode, const TriggerConfiguration& triggerConfig);
	void setShapeDefinitionError(bool value);

	/**
	 * Simplest trigger shape does not require any synchronization - for example if there is only
	 * one primary channel tooth each raising (or falling depending on configuration) front would synchronize
	 */
	bool isSynchronizationNeeded;

	/**
	 * trigger meta information: is second wheel mounted on crank shaft ('false') or cam shaft ('true')
	 */
	bool isSecondWheelCam;
	/**
	 * number of consecutive trigger gaps needed to synchronize
	 */
	int gapTrackingLength = 1;
	/**
	 * special case for triggers which do not provide exact TDC location
	 * For example pick-up in distributor with mechanical ignition firing order control.
	 */
	bool shapeWithoutTdc = false;
	/**
	 * this flag tells us if we should ignore events on second input channel
	 * that's the way to ignore noise from the disconnected wire
	 */
	bool needSecondTriggerInput = false;
	/**
	 * true value here means that we do not have a valid trigger configuration
	 */
	bool shapeDefinitionError = false;

	/**
	 * this variable is incremented after each trigger shape redefinition
	 */
	int version = 0;

	/**
	 * Depending on trigger shape, we use betweeb one and three previous gap ranges to detect synchronizaiton.
	 *
	 * Usually second or third gap is not needed, but some crazy triggers like 36-2-2-2 require two consecutive
	 * gaps ratios to sync
	 */

	float syncronizationRatioFrom[GAP_TRACKING_LENGTH];
	float syncronizationRatioTo[GAP_TRACKING_LENGTH];

	/**
	 * used by NoiselessTriggerDecoder (See TriggerCentral::handleShaftSignal())
	 */
	int syncRatioAvg;

	/**
	 * Trigger indexes within trigger cycle are counted from synchronization point, and all
	 * engine processes are defined in angles from TDC.
	 *
	 * That's the angle distance from trigger event #0 and actual engine TDC
	 *
	 * see also globalTriggerAngleOffset
	 */
	angle_t tdcPosition;

	/**
	 * In case of a multi-channel trigger, do we want to sync based on primary channel only?
	 * See also gapBothDirections
	 */
	bool useOnlyPrimaryForSync;

	// Which edge(s) to consider for finding the sync point: rise, fall, or both
	SyncEdge m_syncEdge;

	// If true, falling edges should be fully ignored on this trigger shape.
	bool useOnlyRisingEdges;

	void calculateExpectedEventCounts();
	size_t calculatePrimaryTeethPerCycle() const;

	size_t getExpectedEventCount(TriggerWheel channelIndex) const;

	/**
	 * This is used for signal validation
	 */
	size_t expectedEventCount[TRIGGER_INPUT_PIN_COUNT];

	/**
	 * How many teeth the primary wheel has per engine cycle, ie the angular resolution of this trigger.
	 * For example 24 for a 12 tooth crank wheel on a four stroke engine.
	 */
	size_t primaryTeethPerCycle;

#if EFI_UNIT_TEST
	/**
	 * These signals are used for trigger export only
	 */
	TriggerWheel triggerSignalIndeces[PRIMARY_TRIGGER_MAX_EVENTS];
	bool triggerSignalStates[PRIMARY_TRIGGER_MAX_EVENTS];
	// see also 'doesTriggerImplyOperationMode'
	bool knownOperationMode = true;
#endif

	/**
	 * pattern.edgeCount is total count of shaft events per CAM or CRANK shaft revolution.
	 * TODO this should be migrated to CRANKshaft revolution, this would go together
	 * this variable is public for performance reasons (I want to avoid costs of method if it's not inlined)
	 * but name is supposed to hint at the fact that decoders should not be assigning to it
	 * Please use "getSize()" function to read this value
	 */
	TriggerPattern pattern;

	bool* const isRiseEvent;

	/**
	 * @param angle (0..1]
	 */
	void addEvent(angle_t angle, bool state, TriggerWheel const channelIndex = TriggerWheel::T_PRIMARY);
	/* (0..720] angle range
	 * Deprecated! many usages should be replaced by addEvent360
	 */
	void addEvent720(angle_t angle, bool state, TriggerWheel const channelIndex = TriggerWheel::T_PRIMARY);

	/**
	 * this method helps us use real world 360 degrees shape for FOUR_STROKE_CAM_SENSOR and FOUR_STROKE_CRANK_SENSOR
	 */
	void addEvent360(angle_t angle, bool state, TriggerWheel const channelIndex = TriggerWheel::T_PRIMARY);

	/**
	 * This version of the method is best when same wheel could be mounted either on crank or cam
	 *
	 * This version of 'addEvent...' family considers the angle duration of operationMode in this trigger
	 * For example, (0..180] for FOUR_STROKE_SYMMETRICAL_CRANK_SENSOR
	 *
	 * TODO: one day kill all usages with FOUR_STROKE_CAM_SENSOR 720 cycle and add runtime prohibition
	 * TODO: for FOUR_STROKE_CAM_SENSOR addEvent360 is the way to go
	 *
	 * @param angle (0..360] or (0..720] depending on configuration
	 */
	void addEventAngle(angle_t angle, bool state, TriggerWheel const channelIndex = TriggerWheel::T_PRIMARY);

	/**
	 * Describe a single physical wheel, in degrees of the wheel itself: one turn is 360, whether it's on the
	 * crank or the cam. (Everything that isn't about the wheel, such as tdcPosition, is in crank degrees.)
	 *
	 * Teeth have to be added in order, and the last one has to end where the pattern does. That's at 360, or
	 * earlier if the wheel repeats and only the first repeat is stored: 180 for FOUR_STROKE_SYMMETRICAL_CRANK_SENSOR.
	 *
	 * For a crank and a cam wheel together there isn't one wheel to measure, so use addEvent720.
	 */

	// One tooth, which rises `width` before `fallAngle`
	void addTooth(angle_t fallAngle, angle_t width);

	/**
	 * A wheel with evenly spaced teeth, some of them missing.
	 *
	 * @param slots how many teeth there would be around the whole wheel if none were missing
	 * @param missing which ones are, counting from 0. If the wheel repeats, only those in the first repeat.
	 * @param toothWidth how much of its slot a tooth fills. Each tooth is at the end of its slot.
	 */
	void addToothedWheel(int slots, std::initializer_list<int> missing = {}, float toothWidth = 0.5f);

	/* (0..720] angle range
	 * Deprecated?
	 */
	void
	addEventClamped(angle_t angle, bool state, TriggerWheel const channelIndex, float filterLeft, float filterRight);
	operation_mode_e getWheelOperationMode() const;

	void initialize(operation_mode_e operationMode, SyncEdge syncEdge);
	void setTriggerSynchronizationGap(float syncRatio);
	void setTriggerSynchronizationGap3(int index, float syncRatioFrom, float syncRatioTo);
	void setTriggerSynchronizationGap2(float syncRatioFrom, float syncRatioTo);
	void setSecondTriggerSynchronizationGap(float syncRatio);
	void setSecondTriggerSynchronizationGap2(float syncRatioFrom, float syncRatioTo);
	void setThirdTriggerSynchronizationGap(float syncRatio);
	/**
	 * this one is per CRANKshaft revolution
	 */
	size_t getLength() const;
	size_t getSize() const;

	int getTriggerWaveformSynchPointIndex() const;

	/**
	 * This private method should only be used to prepare the array of pre-calculated values
	 * See eventAngles array
	 */
	angle_t getAngle(int edgeIndex) const;

	angle_t getCycleDuration() const;

	// Returns true if this trigger alone can fully sync the current engine for sequential mode.
	bool needsDisambiguation() const;

	/**
	 * index of synchronization event within TriggerWaveform
	 * See findTriggerZeroEventIndex()
	 */
	expected<uint32_t> triggerShapeSynchPointIndex = unexpected;

	void initializeSyncPoint(TriggerDecoderBase& state, const TriggerConfiguration& triggerConfiguration);

	uint16_t findAngleIndex(TriggerFormDetails* details, angle_t angle) const;

private:
	/**
	 * These angles are in trigger DESCRIPTION coordinates - i.e. the way you add events while declaring trigger shape
	 */
	angle_t getSwitchAngle(int index) const;

	// How far the wheel turns in one time through this pattern, in degrees of the wheel
	angle_t getWheelDuration() const;

	/**
	 * This variable is used to confirm that events are added in the right order.
	 * todo: this variable is probably not needed, could be reimplemented by accessing by index
	 */
	angle_t previousAngle;
	/**
	 * this is part of performance optimization
	 */
	operation_mode_e m_operationMode;

	const size_t m_capacity;
};

// A separate base so that the arrays exist before the TriggerWaveform constructor initializes them
template <size_t TCapacity>
struct TriggerWaveformStorage {
	float m_switchTimes[TCapacity];
	uint8_t m_channelStates[TCapacity];
	bool m_isRiseEvent[TCapacity];
};

template <size_t TCapacity>
class TriggerWaveformWithCapacity : private TriggerWaveformStorage<TCapacity>, public TriggerWaveform {
public:
	TriggerWaveformWithCapacity()
		: TriggerWaveform(this->m_switchTimes, this->m_channelStates, this->m_isRiseEvent, TCapacity) {}
};

// The primary (crank or cam) trigger, which can be any pattern including a custom toothed wheel
using PrimaryTriggerWaveform = TriggerWaveformWithCapacity<PRIMARY_TRIGGER_MAX_EVENTS>;

// Maximum events in a VVT cam shape. These are only ever the built-in cam patterns (see
// getVvtTriggerType()), the largest of which is the Nissan MR18 cam.
#define CAM_TRIGGER_MAX_EVENTS 32
using CamTriggerWaveform = TriggerWaveformWithCapacity<CAM_TRIGGER_MAX_EVENTS>;

/**
 * Misc values calculated from TriggerWaveform
 */
class TriggerFormDetails {
public:
	void prepareEventAngles(TriggerWaveform* shape);

	/**
	 * These angles are in event coordinates - with synchronization point located at angle zero.
	 * These values are pre-calculated for performance reasons.
	 */
	angle_t eventAngles[TRIGGER_CYCLE_MAX_EVENTS];
};
