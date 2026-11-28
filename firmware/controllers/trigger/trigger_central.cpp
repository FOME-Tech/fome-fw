/*
 * @file	trigger_central.cpp
 * Here we have a bunch of higher-level methods which are not directly related to actual signal decoding
 *
 * @date Feb 23, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#include "trigger_central.h"
#include "trigger_decoder.h"
#include "main_trigger_callback.h"

#include "local_version_holder.h"
#include "trigger_simulator.h"
#include "trigger_emulator_algo.h"

#include "main_trigger_callback.h"
#include "status_loop.h"
#include "engine_sniffer.h"
#include "auto_generated_sync_edge.h"

#if EFI_TUNER_STUDIO
#include "tunerstudio.h"
#endif /* EFI_TUNER_STUDIO */

#if EFI_ENGINE_SNIFFER
WaveChart waveChart;
#endif /* EFI_ENGINE_SNIFFER */

#define TRIGGER_WAVEFORM(x) getTriggerCentral()->triggerShape.x

#if EFI_SHAFT_POSITION_INPUT

EngPhase TriggerCentral::toEngPhase(const TrgPhase& trgPhase) const {
	// Adjust so currentPhase is in engine-space angle, not trigger-space angle
	return {wrapAngleMethod(
			trgPhase.angle - triggerShape.tdcPosition - engineConfiguration->globalTriggerAngleOffset +
					triggerState.m_phaseAdjustment,
			"currentEnginePhase",
			ObdCode::CUSTOM_ERR_6555)};
}

TrgPhase TriggerCentral::toTrgPhase(const EngPhase& engPhase) const {
	return {wrapAngleMethod(
			engPhase.angle + triggerShape.tdcPosition + engineConfiguration->globalTriggerAngleOffset -
					triggerState.m_phaseAdjustment,
			"currentEnginePhase",
			ObdCode::CUSTOM_ERR_6555)};
}

TriggerCentral::TriggerCentral()
	: vvtPosition()
	, triggerState("TRG") {
	resetCounters();
	triggerState.resetState();
}

expected<angle_t> TriggerCentral::getVVTPosition(uint8_t bankIndex, uint8_t camIndex) {
	if (bankIndex >= BANKS_COUNT || camIndex >= CAMS_PER_BANK) {
		return unexpected;
	}

	auto& vvt = vvtPosition[bankIndex][camIndex];

	if (vvt.t.hasElapsedSec(1)) {
		// 1s timeout on VVT angle
		return unexpected;
	} else {
		return vvt.angle;
	}
}

/**
 * @return angle since trigger synchronization point, NOT angle since TDC.
 */
expected<TrgPhase> TriggerCentral::getCurrentEnginePhase(efitick_t nowNt) const {
	floatus_t oneDegreeUs = engine->rpmCalculator.oneDegreeUs;

	if (std::isnan(oneDegreeUs)) {
		return unexpected;
	}

	float elapsed;
	TrgPhase toothPhase;

	{
		// under lock to avoid mismatched tooth phase and time
		chibios_rt::CriticalSectionLocker csl;

		elapsed = m_lastToothTimer.getElapsedUs(nowNt);
		toothPhase = m_lastToothPhaseFromSyncPoint;
	}

	return toothPhase + elapsed / oneDegreeUs;
}

/**
 * todo: why is this method NOT reciprocal to getRpmMultiplier?!
 */
int getCrankDivider(operation_mode_e operationMode) {
	switch (operationMode) {
		case FOUR_STROKE_CRANK_SENSOR:
			return 2;
		case FOUR_STROKE_SYMMETRICAL_CRANK_SENSOR:
			return SYMMETRICAL_CRANK_SENSOR_DIVIDER;
		case FOUR_STROKE_THREE_TIMES_CRANK_SENSOR:
			return SYMMETRICAL_THREE_TIMES_CRANK_SENSOR_DIVIDER;
		case FOUR_STROKE_FIVE_TIMES_CRANK_SENSOR:
			return SYMMETRICAL_FIVE_TIMES_CRANK_SENSOR_DIVIDER;
		case FOUR_STROKE_TWELVE_TIMES_CRANK_SENSOR:
			return SYMMETRICAL_TWELVE_TIMES_CRANK_SENSOR_DIVIDER;
		case OM_NONE:
		case FOUR_STROKE_CAM_SENSOR:
		case TWO_STROKE:
			// That's easy - trigger cycle matches engine cycle
			return 1;
	}

	firmwareError("unexpected operationMode in getCrankDivider");

	return 1;
}

angle_t TriggerCentral::syncAndReport(int divider, int remainder) {
	angle_t engineCycle = getEngineCycle(getEngineRotationState()->getOperationMode());

	return triggerState.syncEnginePhase(divider, remainder, engineCycle);
}

/**
 * Which crank revolution a cam sync event belongs to is decided by which crank revolution it arrives in,
 * so the decision changes at every crank sync point. A cam tooth close to one of those can land on
 * either side of it from one cycle to the next (belt flex, a cam phaser moving, or the order the two
 * events are processed in), and engine phase is then wrong by a crank revolution.
 * https://github.com/rusefi/rusefi/issues/3269
 */
static void checkCamSyncPosition(TrgPhase camPhase, int crankDivider, angle_t engineCycle) {
	float boundarySpacing = engineCycle / crankDivider;

	float sinceBoundary = std::fmod(camPhase.angle, boundarySpacing);
	if (sinceBoundary < 0) {
		sinceBoundary += boundarySpacing;
	}

	float fromNearestBoundary = std::min(sinceBoundary, boundarySpacing - sinceBoundary);

	if (fromNearestBoundary < 7) {
		warning(ObdCode::CUSTOM_VVT_SYNC_POSITION, "VVT sync position too close to trigger sync");
	}
}

// Which crank revolution (modulo the crank divider) the cam sync event is in, or -1 if this cam mode
// doesn't give engine phase
static int camSyncRemainder(vvt_mode_e vvtMode) {
	switch (vvtMode) {
		case VVT_MAP_V_TWIN:
		case VVT_MITSUBISHI_4G63:
		case VVT_MITSUBISHI_4G9x:
			return 1;
		case VVT_SINGLE_TOOTH:
		case VVT_NISSAN_VQ:
		case VVT_BOSCH_QUICK_START:
		case VVT_MIATA_NB:
		case VVT_MIATA_NA:
		case VVT_TOYOTA_3_TOOTH:
		case VVT_TOYOTA_4_1:
		case VVT_FORD_ST170:
		case VVT_BARRA_3_PLUS_1:
		case VVT_NISSAN_MR:
		case VVT_MAZDA_SKYACTIV:
		case VVT_MAZDA_L:
		case VVT_MITSUBISHI_3A92:
		case VVT_MITSUBISHI_6G75:
		case VVT_HONDA_K_EXHAUST:
		case VVT_HONDA_K24Z_EXHAUST:
		case VVT_HONDA_J_6_2:
			return 0;
		case VVT_HONDA_K_INTAKE:
		case VVT_INACTIVE:
			return -1;
	}

	return -1;
}

// camPhase is where the cam sync event happened, in trigger phase
static void adjustCrankPhase(int camIndex, TrgPhase camPhase) {
	{
		float rpm = Sensor::getOrZero(SensorType::Rpm);

		float minSyncThreshold = engineConfiguration->minCamPhaseResolveRpm;
		bool isBelowMinSync = minSyncThreshold != 0 && rpm < minSyncThreshold;

		float maxSyncThreshold = engineConfiguration->maxCamPhaseResolveRpm;
		bool isAboveMaxSync = maxSyncThreshold != 0 && rpm > maxSyncThreshold;

		if (isBelowMinSync || isAboveMaxSync) {
			// The user has elected to stop trying to resolve crank phase above/below some RPM.
			// Maybe their cam sensor only works at low RPM, high RPM, or something.
			// Anyway, don't try to change crank phase at all.
			return;
		}
	}

	operation_mode_e operationMode = getEngineRotationState()->getOperationMode();

	auto crankDivider = getCrankDivider(operationMode);
	if (crankDivider == 1) {
		// Crank divider of 1 means there's no ambiguity, so don't try to resolve it
		return;
	}

	int remainder = camSyncRemainder(engineConfiguration->vvtMode[camIndex]);
	if (remainder < 0) {
		return;
	}

	checkCamSyncPosition(camPhase, crankDivider, getEngineCycle(operationMode));

	getTriggerCentral()->syncAndReport(crankDivider, remainder);
}

/**
 * See also wrapAngle
 */
static angle_t wrapVvt(angle_t vvtPosition, int period) {
	// Wrap VVT position in to the range [-360, 360)
	while (vvtPosition < -period / 2) {
		vvtPosition += period;
	}
	while (vvtPosition >= period / 2) {
		vvtPosition -= period;
	}
	return vvtPosition;
}

static angle_t wrapVvtForCamType(angle_t vvtPosition, vvt_mode_e mode) {
	// this could be just an 'if' but let's have it expandable for future use :)
	switch (mode) {
		case VVT_HONDA_K_INTAKE:
			// honda K has four tooth in VVT intake trigger
			// so we just wrap each of those to 720 / 4
		case VVT_TOYOTA_3_TOOTH:
			// Toyota 3 tooth vvt angle comes pre-wrapped,
			// so just ensure the crankOffset didn't break it
			return wrapVvt(vvtPosition, 180);
		default:
			// "normal" cam patterns: wrap in to +-360 deg
			return wrapVvt(vvtPosition, FOUR_STROKE_CYCLE_DURATION);
	}
}

static void logVvtFront(bool isRising, efitick_t nowNt, int index) {
	// If we care about both edges OR displayLogicLevel is set, log every front exactly as it is
	addEngineSnifferVvtEvent(nowNt, index, isRising);

#if EFI_TOOTH_LOGGER
	LogCamTriggerTooth(nowNt, index, isRising);
#endif /* EFI_TOOTH_LOGGER */
}

void hwHandleVvtCamSignal(bool isRising, efitick_t nowNt, int index) {
	ScopePerf perf(PE::VvtHandleShaftSignal);

	TriggerCentral* tc = getTriggerCentral();
	if (tc->directSelfStimulation || !tc->hwTriggerInputEnabled) {
		// sensor noise + self-stim = loss of trigger sync
		return;
	}

	// Invert if so configured
	isRising ^= engineConfiguration->invertCamVVTSignal;

	logVvtFront(isRising, nowNt, index);

	int bankIndex = index / CAMS_PER_BANK;
	int camIndex = index % CAMS_PER_BANK;

	if (engineConfiguration->vvtMode[camIndex] == VVT_INACTIVE) {
		warning(ObdCode::CUSTOM_VVT_MODE_NOT_SELECTED, "VVT: event on %d but no mode", camIndex);
	}

	const auto& vvtShape = tc->vvtShape[camIndex];

	bool isVvtWithRealDecoder = tc->vvtTriggerConfiguration[camIndex].needsTriggerDecoder();

	// Non real decoders only use the rising edge
	bool vvtUseOnlyRise = !isVvtWithRealDecoder || vvtShape.useOnlyRisingEdges;
	if (vvtUseOnlyRise && !isRising) {
		// This edge is unimportant, ignore it.
		return;
	}

	TriggerDecoderBase& vvtDecoder = tc->vvtState[bankIndex][camIndex];

	// The cam decoder doesn't need the crank, so feed it every edge, including while the crank is
	// unsynchronized (cranking, or resyncing after a crank trigger error). If it missed edges it would
	// lose its own sync, or worse, find a false sync point and give the crank the wrong phase.
	if (isVvtWithRealDecoder) {
		vvtDecoder.decodeTriggerEvent(
				"vvt",
				vvtShape,
				nullptr,
				tc->vvtTriggerConfiguration[camIndex],
				isRising ? TriggerEvent::PrimaryRising : TriggerEvent::PrimaryFalling,
				nowNt);
	} else {
		vvtDecoder.logEdgeCounters(isRising);
	}

	// Everything from here on compares the cam against crank position, which needs crank sync
	if (!tc->triggerState.getShaftSynchronized()) {
		return;
	}

	auto currentTrgPhase = tc->getCurrentEnginePhase(nowNt);
	if (!currentTrgPhase) {
		// If we couldn't resolve engine speed (yet primary trigger is sync'd), this
		// probably means that we have partial crank sync, but not RPM information yet
		return;
	}

	// convert trigger cycle angle into engine cycle angle
	auto currentEnginePhase = tc->toEngPhase(currentTrgPhase.Value);
	// https://github.com/rusefi/rusefi/issues/1713 currentPosition could be negative that's expected

#if EFI_UNIT_TEST
	tc->currentVVTEventPosition[bankIndex][camIndex] = currentEnginePhase.angle;
#endif // EFI_UNIT_TEST

	if (isVvtWithRealDecoder && (!vvtDecoder.getShaftSynchronized() || vvtDecoder.currentCycle.current_index != 0)) {
		// Not in sync or this is not sync tooth - exiting
		return;
	}

	auto vvtPosition = engineConfiguration->vvtOffsets[bankIndex * CAMS_PER_BANK + camIndex] - currentEnginePhase.angle;

	switch (engineConfiguration->vvtMode[camIndex]) {
		case VVT_TOYOTA_3_TOOTH: {
			// Only consider teeth with a sensible VVT angle - this is guaranteed to work so long
			// as the range we check is < 120 deg

			// Wrap to +-180 deg
			vvtPosition = wrapVvt(vvtPosition, 360);

			// Check whether the position is
			// - within range (no resync, just report VVT position)
			// - within range but 360 deg out (engine needs resync)
			bool inRange = vvtPosition > -37 && vvtPosition < 80;

			if (!inRange) {
				return;
			}

		} break;
		default:
			// else, do nothing
			break;
	}

	// Only do engine sync using one cam, other cams just provide VVT position.
	if (index == engineConfiguration->engineSyncCam) {
		angle_t phaseAdjustmentBefore = tc->triggerState.m_phaseAdjustment;
		adjustCrankPhase(camIndex, currentTrgPhase.Value);
		angle_t phaseAdjustmentAfter = tc->triggerState.m_phaseAdjustment;

		// vvtPosition was measured against the engine phase from before this event. If this event changed
		// it (the first sync, or a correction), measure against the new one instead.
		vvtPosition -= phaseAdjustmentAfter - phaseAdjustmentBefore;
	}

	// Wrap the vvt position back in to the reasonable range
	vvtPosition = wrapVvtForCamType(vvtPosition, engineConfiguration->vvtMode[camIndex]);

	// Only record VVT position if we have full engine sync - may be bogus before that point
	auto& vvtPos = tc->vvtPosition[bankIndex][camIndex];
	if (tc->triggerState.hasSynchronizedPhase()) {
		vvtPos.angle = vvtPosition;
		vvtPos.t.reset(nowNt);
	} else {
		// Reset the timer to long ago to force-invalidate the VVT position
		vvtPos.t.reset(INT64_MIN / 8);
	}
}

int triggerReentrant = 0;
int maxTriggerReentrant = 0;
uint32_t triggerDuration;
uint32_t triggerMaxDuration = 0;

/**
 * This function is called by all "hardaware" trigger inputs:
 *  - Hardware triggers
 *  - Trigger replay from CSV (unit tests)
 */
void hwHandleShaftSignal(int signalIndex, bool isRising, efitick_t timestamp) {
	TriggerCentral* tc = getTriggerCentral();
	ScopePerf perf(PE::HandleShaftSignal);

	if (tc->directSelfStimulation || !tc->hwTriggerInputEnabled) {
		// sensor noise + self-stim = loss of trigger sync
		return;
	}

	handleShaftSignal(signalIndex, isRising, timestamp);
}

// Handle all shaft signals - hardware or emulated both
void handleShaftSignal(int signalIndex, bool isRising, efitick_t timestamp) {
	bool isPrimary = signalIndex == 0;
	if (!isPrimary && !TRIGGER_WAVEFORM(needSecondTriggerInput)) {
		return;
	}

	TriggerEvent signal;
	if (isRising) {
		signal = isPrimary ? (engineConfiguration->invertPrimaryTriggerSignal ? TriggerEvent::PrimaryFalling
																			  : TriggerEvent::PrimaryRising)
						   : (engineConfiguration->invertSecondaryTriggerSignal ? TriggerEvent::SecondaryFalling
																				: TriggerEvent::SecondaryRising);
	} else {
		signal = isPrimary ? (engineConfiguration->invertPrimaryTriggerSignal ? TriggerEvent::PrimaryRising
																			  : TriggerEvent::PrimaryFalling)
						   : (engineConfiguration->invertSecondaryTriggerSignal ? TriggerEvent::SecondaryRising
																				: TriggerEvent::SecondaryFalling);
	}

	// Don't accept trigger input in case of some problems
	if (!getLimpManager()->allowTriggerInput()) {
		return;
	}

#if EFI_TOOTH_LOGGER
	// Log to the Tunerstudio tooth logger
	// We want to do this before anything else as we
	// actually want to capture any noise/jitter that may be occurring

	LogPrimaryTriggerTooth(timestamp, isRising);
#endif /* EFI_TOOTH_LOGGER */

	if (!isUsefulSignal(signal, getTriggerCentral()->triggerShape)) {
		// This is a falling edge in rise-only mode (etc), drop it
		return;
	}

	uint32_t triggerHandlerEntryTime = getTimeNowLowerNt();
	if (triggerReentrant > maxTriggerReentrant) {
		maxTriggerReentrant = triggerReentrant;
	}
	triggerReentrant++;

	getTriggerCentral()->handleShaftSignal(signal, timestamp);

	triggerReentrant--;
	triggerDuration = getTimeNowLowerNt() - triggerHandlerEntryTime;
	triggerMaxDuration = std::max(triggerMaxDuration, triggerDuration);
}

void TriggerCentral::resetCounters() {
	triggerState.hasSignal = false;
	triggerState.edgeCountRise = 0;
	triggerState.edgeCountFall = 0;

	for (int i = 0; i < 2; i++) {
		for (int j = 0; j < 2; j++) {
			vvtState[i][j].hasSignal = false;
			vvtState[i][j].edgeCountRise = 0;
			vvtState[i][j].edgeCountFall = 0;
		}
	}
}

static const int wheelIndeces[4] = {0, 0, 1, 1};

static void
reportEventToWaveChart(efitick_t timestamp, TriggerEvent ckpSignalType, int triggerEventIndex, bool addOppositeEvent) {
	if (!getTriggerCentral()->isEngineSnifferEnabled) { // this is here just as a shortcut so that we avoid engine
														// sniffer as soon as possible
		return; // engineSnifferRpmThreshold is accounted for inside getTriggerCentral()->isEngineSnifferEnabled
	}

	int wheelIndex = wheelIndeces[(int)ckpSignalType];

	bool isUp = isTriggerUpEvent(ckpSignalType);

	addEngineSnifferCrankEvent(timestamp, wheelIndex, triggerEventIndex, isUp);
	if (addOppositeEvent) {
		// let's add the opposite event right away
		addEngineSnifferCrankEvent(timestamp, wheelIndex, triggerEventIndex, !isUp);
	}
}

void TriggerCentral::decodeMapCam(efitick_t timestamp, EngPhase currentPhase) {
	if (engineConfiguration->vvtMode[0] == VVT_MAP_V_TWIN &&
		Sensor::getOrZero(SensorType::Rpm) < engineConfiguration->cranking.rpm) {
		// we are trying to figure out which 360 half of the total 720 degree cycle is which, so we compare those in 360
		// degree sense.
		auto toothAngle360 = currentPhase.angle;
		while (toothAngle360 >= 360) {
			toothAngle360 -= 360;
		}

		if (mapCamPrevToothAngle < engineConfiguration->mapCamDetectionAnglePosition &&
			toothAngle360 > engineConfiguration->mapCamDetectionAnglePosition) {
			// we are somewhere close to 'mapCamDetectionAnglePosition'

			// warning: hack hack hack
			float map = engine->outputChannels.instantMAPValue;

			// Compute diff against the last time we were here
			float diff = map - mapCamPrevCycleValue;
			mapCamPrevCycleValue = map;

			if (diff > 0) {
				hwHandleVvtCamSignal(true, timestamp, /*index*/ 0);
				hwHandleVvtCamSignal(false, timestamp, /*index*/ 0);
#if EFI_UNIT_TEST
				// hack? feature? existing unit test relies on VVT phase available right away
				// but current implementation which is based on periodicFastCallback would only make result available on
				// NEXT tooth
				getLimpManager()->onFastCallback();
#endif // EFI_UNIT_TEST
			}

			mapVvt_MAP_AT_SPECIAL_POINT = map;
			mapVvt_MAP_AT_DIFF = diff;
		}

		mapCamPrevToothAngle = toothAngle360;
	}
}

bool TriggerCentral::isToothExpectedNow(efitick_t timestamp) {
	// Check that the expected next phase (from the last tooth) is close to the actual current phase:
	// basically, check that the tooth width is correct
	auto estimatedCurrentPhase = getCurrentEnginePhase(timestamp);
	auto lastToothPhase = m_lastToothPhaseFromSyncPoint;

	if (expectedNextPhase && estimatedCurrentPhase) {
		float angleError = expectedNextPhase.Value - estimatedCurrentPhase.Value;

		// Wrap around correctly at the end of the cycle
		float cycle = getEngineState()->engineCycle;
		if (angleError < -cycle / 2) {
			angleError += cycle;
		}

		triggerToothAngleError = angleError;

		// Only perform checks if engine is spinning quickly
		// All kinds of garbage happens while cranking
		if (Sensor::getOrZero(SensorType::Rpm) > 1000) {
			// Now compute how close we are to the last tooth decoded
			float angleSinceLastTooth = estimatedCurrentPhase.Value - lastToothPhase;
			if (angleSinceLastTooth < 0.5f) {
				// This tooth came impossibly early, ignore it
				// This rejects things like doubled edges, for example:
				//             |-| |----------------
				//             | | |
				// ____________| |_|
				//             1   2
				//     #1 will be decoded
				//     #2 will be ignored
				// We're not sure which edge was the "real" one, but they were close enough
				// together that it doesn't really matter.
				warning(ObdCode::CUSTOM_PRIMARY_DOUBLED_EDGE,
						"doubled trigger edge after %.2f deg at #%lu",
						angleSinceLastTooth,
						triggerState.currentCycle.current_index);

				return false;
			}

			// Absolute error from last tooth
			float absError = std::abs(angleError);
			if (absError > 10 && absError < 180) {
				// This tooth came at a very unexpected time, ignore it
				warning(ObdCode::CUSTOM_PRIMARY_BAD_TOOTH_TIMING,
						"tooth #%lu error of %.1f",
						triggerState.currentCycle.current_index,
						angleError);

				// TODO: this causes issues with some real engine logs, should it?
				// return false;
			}
		}
	} else {
		triggerToothAngleError = 0;
	}

	// We aren't ready to reject unexpected teeth, so accept this tooth
	return true;
}

/**
 * This method is NOT invoked for VR falls.
 */
void TriggerCentral::handleShaftSignal(TriggerEvent signal, efitick_t timestamp) {
	if (triggerShape.shapeDefinitionError) {
		// trigger is broken, we cannot do anything here
		warning(ObdCode::CUSTOM_ERR_UNEXPECTED_SHAFT_EVENT, "Shaft event while trigger is mis-configured");
		return;
	}

	if (!isToothExpectedNow(timestamp)) {
		triggerIgnoredToothCount++;
		return;
	}

	isSpinningJustForWatchdog = true;

	// If we've gone a long time without a tooth, reset the tooth skip counter
	if (m_lastEventTimer.hasElapsedSec(1)) {
		m_skipTeethCount = 0;
	}

	m_lastEventTimer.reset(timestamp);

	// If we haven't skipped enough teeth yet, skip this one
	if (m_skipTeethCount < engineConfiguration->triggerSkipPulses) {
		m_skipTeethCount++;
		return;
	}

	// Decode the trigger!
	auto decodeResult = triggerState.decodeTriggerEvent(
			"trigger", triggerShape, engine, primaryTriggerConfiguration, signal, timestamp);

	// Don't propagate state if we don't know where we are
	if (!decodeResult) {
		// We don't have sync, but report to the wave chart anyway as index 0.
		reportEventToWaveChart(timestamp, signal, 0, triggerShape.useOnlyRisingEdges);

		expectedNextPhase = unexpected;

		// Teeth can't be counted until decoding resumes
		m_hasRotationReference = false;

		return;
	}

	ScopePerf perf(PE::ShaftPositionListeners);

	/**
	 * If we only have a crank position sensor with four stroke, here we are extending crank revolutions with a 360
	 * degree cycle into a four stroke, 720 degrees cycle.
	 */
	int crankDivider = getCrankDivider(triggerShape.getWheelOperationMode());
	int crankInternalIndex = triggerState.getCrankSynchronizationCounter() % crankDivider;
	int triggerIndexForListeners = decodeResult.Value.CurrentIndex + (crankInternalIndex * triggerShape.getSize());

	reportEventToWaveChart(timestamp, signal, triggerIndexForListeners, triggerShape.useOnlyRisingEdges);

	// Look up this tooth's angle from the sync point. If this tooth is the sync point, we'll get 0 here.
	TrgPhase currentTrgPhase{getTriggerCentral()->triggerFormDetails.eventAngles[triggerIndexForListeners]};

	// Record precise time and phase of the engine. This is used for VVT decode, and to check that the
	// trigger pattern selected matches reality (ie, we check the next tooth is where we think it should be)
	{
		// under lock to avoid mismatched tooth phase and time
		chibios_rt::CriticalSectionLocker csl;

		m_lastToothTimer.reset(timestamp);
		m_lastToothPhaseFromSyncPoint = currentTrgPhase;
	}

	EngPhase currentEnginePhase = toEngPhase(currentTrgPhase);
	currentEngineDecodedPhase = currentEnginePhase.angle;

	// TODO: is this logic to compute next trigger tooth angle correct?
	auto nextToothIndex = triggerIndexForListeners;
	TrgPhase nextPhase;

	do {
		// I don't love this.
		nextToothIndex = (nextToothIndex + 1) % engineCycleEventCount;
		nextPhase = {getTriggerCentral()->triggerFormDetails.eventAngles[nextToothIndex]};
		wrapAngle(nextPhase.angle, "nextEnginePhase", ObdCode::CUSTOM_ERR_6555);
	} while (nextPhase == currentTrgPhase);

	expectedNextPhase = nextPhase;

	if (engine->rpmCalculator.getCachedRpm() > 0 && triggerIndexForListeners == 0) {
		engine->module<TpsAccelEnrichment>()->onEngineCycleTps();
	}

	EnginePhaseInfo phaseInfo{
			.timestamp = timestamp,

			.currentTrgPhase = currentTrgPhase,
			.nextTrgPhase = nextPhase,

			.currentEngPhase = currentEnginePhase,
			.nextEngPhase = toEngPhase(nextPhase),
	};

	// Update engine RPM
	rpmShaftPositionCallback(triggerIndexForListeners, phaseInfo);

	// After the RPM update, so that a gap in decoding is estimated with the speed now as well as before
	updateRotation(timestamp, phaseInfo.currentEngPhase, phaseInfo.nextEngPhase);
	phaseInfo.rotation = m_rotation;
	phaseInfo.phaseLabelJumpCount = phaseLabelJumpCount;

	// Schedule the TDC mark
	tdcMarkCallback(triggerIndexForListeners, timestamp);

	// Handle ignition and injection
	mainTriggerCallback(triggerIndexForListeners, phaseInfo);

	// Decode the MAP based "cam" sensor
	decodeMapCam(timestamp, currentEnginePhase);
}

void TriggerCentral::updateRotation(efitick_t timestamp, EngPhase currentPhase, EngPhase nextPhase) {
	float cycle = engine->engineState.engineCycle;
	floatus_t oneDegreeUs = engine->rpmCalculator.oneDegreeUs;

	float advance;

	if (m_hasRotationReference) {
		// The previous tooth said how far away this one would be. Tooth spacing comes from the trigger shape,
		// so it's right even if the engine phase was relabeled in between.
		advance = m_predictedSpacing;

		// Did the label move? It does when the cam syncs or corrects the engine phase.
		float labelError = wrapToPeriod(currentPhase.angle - m_predictedPhase.angle + cycle / 2, cycle) - cycle / 2;
		if (std::abs(labelError) > 0.5f) {
			phaseLabelJumpCount++;
		}
	} else if (m_hasCountedTooth) {
		// Teeth went uncounted while decoding was lost: estimate how far the engine turned from the time
		// that passed. Using the slower of the speeds before and after biases the estimate low, which
		// errs towards missing an event rather than repeating one. Either speed may be unknown (RPM can
		// read zero after a trigger error), in which case use the other.
		bool knownBefore = m_lastCountedOneDegreeUs > 0;
		bool knownAfter = oneDegreeUs > 0;
		floatus_t slower = knownBefore && knownAfter ? std::max(oneDegreeUs, m_lastCountedOneDegreeUs)
						 : knownBefore				 ? m_lastCountedOneDegreeUs
													 : oneDegreeUs;
		float elapsedUs = NT2US(timestamp - m_lastCountedToothTime);

		// Without a speed, treat it as long ago: two cycles is enough for anything counting on this to start
		// over
		advance = 2 * cycle;
		if (knownBefore || knownAfter) {
			advance = std::min(advance, elapsedUs / slower);
		}
	} else {
		// First tooth ever: nothing to measure from
		advance = 2 * cycle;
	}

	m_rotation += static_cast<uint32_t>(advance * rotationUnitsPerDegree + 0.5f);

	m_predictedPhase = nextPhase;
	m_predictedSpacing = wrapToPeriod(nextPhase.angle - currentPhase.angle, cycle);
	m_hasRotationReference = true;

	m_lastCountedToothTime = timestamp;
	m_lastCountedOneDegreeUs = oneDegreeUs;
	m_hasCountedTooth = true;
}

static void triggerShapeInfo() {
	TriggerWaveform& shape = getTriggerCentral()->triggerShape;
	TriggerFormDetails& triggerFormDetails = getTriggerCentral()->triggerFormDetails;
	efiPrintf("syncEdge=%s", getSyncEdge(TRIGGER_WAVEFORM(m_syncEdge)));
	efiPrintf(
			"gap from %.2f to %.2f",
			TRIGGER_WAVEFORM(syncronizationRatioFrom[0]),
			TRIGGER_WAVEFORM(syncronizationRatioTo[0]));

	for (size_t i = 0; i < shape.getSize(); i++) {
		efiPrintf("event %d %.2f", i, triggerFormDetails.eventAngles[i]);
	}
}

void triggerInfo() {
#if EFI_PROD_CODE || EFI_SIMULATOR
	TriggerCentral* tc = getTriggerCentral();
	TriggerWaveform& ts = tc->triggerShape;

	efiPrintf(
			"Template %s (%d) trigger %s (%d) syncEdge=%s tdcOffset=%.2f",
			getEngine_type_e(engineConfiguration->engineType),
			(int)engineConfiguration->engineType,
			getTrigger_type_e(engineConfiguration->trigger.type),
			(int)engineConfiguration->trigger.type,
			getSyncEdge(TRIGGER_WAVEFORM(m_syncEdge)),
			TRIGGER_WAVEFORM(tdcPosition));

	if (engineConfiguration->trigger.type == trigger_type_e::TT_TOOTHED_WHEEL) {
		efiPrintf(
				"total %d/skipped %d",
				engineConfiguration->trigger.customTotalToothCount,
				engineConfiguration->trigger.customSkippedToothCount);
	}

	efiPrintf(
			"expected cycle events %d/%d",
			TRIGGER_WAVEFORM(getExpectedEventCount(TriggerWheel::T_PRIMARY)),
			TRIGGER_WAVEFORM(getExpectedEventCount(TriggerWheel::T_SECONDARY)));

	efiPrintf(
			"trigger type=%d/need2ndChannel=%s",
			(int)engineConfiguration->trigger.type,
			boolToString(TRIGGER_WAVEFORM(needSecondTriggerInput)));

	efiPrintf(
			"synchronizationNeeded=%s/isError=%s/total errors=%d ord_err=%lu/total revolutions=%d/self=%s",
			boolToString(ts.isSynchronizationNeeded),
			boolToString(tc->isTriggerDecoderError()),
			tc->triggerState.triggerErrorCounter,
			tc->triggerState.orderingErrorCounter,
			tc->triggerState.getCrankSynchronizationCounter(),
			boolToString(tc->directSelfStimulation));

	if (TRIGGER_WAVEFORM(isSynchronizationNeeded)) {
		efiPrintf(
				"gap from %.2f to %.2f",
				TRIGGER_WAVEFORM(syncronizationRatioFrom[0]),
				TRIGGER_WAVEFORM(syncronizationRatioTo[0]));
	}

#endif /* EFI_PROD_CODE || EFI_SIMULATOR */

#if EFI_PROD_CODE
	efiPrintf("primary trigger input: %s", hwPortname(engineConfiguration->triggerInputPins[0]));
	efiPrintf(
			"primary trigger simulator: %s freq=%d",
			hwPortname(engineConfiguration->triggerSimulatorPins[0]),
			engineConfiguration->triggerSimulatorRpm);

	if (ts.needSecondTriggerInput) {
		efiPrintf("secondary trigger input: %s", hwPortname(engineConfiguration->triggerInputPins[1]));
#if EFI_EMULATE_POSITION_SENSORS
		extern PwmConfig triggerSignal;

		efiPrintf(
				"secondary trigger simulator: %s phase=%d",
				hwPortname(engineConfiguration->triggerSimulatorPins[1]),
				triggerSignal.safe.phaseIndex);
#endif /* EFI_EMULATE_POSITION_SENSORS */
	}

	for (int camInputIndex = 0; camInputIndex < CAM_INPUTS_COUNT; camInputIndex++) {
		if (isBrainPinValid(engineConfiguration->camInputs[camInputIndex])) {
			int camLogicalIndex = camInputIndex % CAMS_PER_BANK;
			efiPrintf(
					"VVT input: %s mode %s",
					hwPortname(engineConfiguration->camInputs[camInputIndex]),
					getVvt_mode_e(engineConfiguration->vvtMode[camLogicalIndex]));
		}
	}

	efiPrintf("totalTriggerHandlerMaxTime=%lu", triggerMaxDuration);

#endif /* EFI_PROD_CODE */

#if EFI_ENGINE_SNIFFER
	efiPrintf("engine sniffer current size=%d", waveChart.getSize());
#endif /* EFI_ENGINE_SNIFFER */
}

static void resetRunningTriggerCounters() {
#if !EFI_UNIT_TEST
	getTriggerCentral()->resetCounters();
	triggerInfo();
#endif
}

void onConfigurationChangeTriggerCallback() {
	static_assert(
			std::extent<decltype(engine_configuration_s::camInputs)>::value ==
			std::extent<decltype(engine_configuration_s::vvtOffsets)>::value);

	bool changed = false;

	for (size_t camIndex = 0; camIndex < efi::size(engineConfiguration->camInputs); camIndex++) {
		changed |= isConfigurationChanged(camInputs[camIndex]);
		changed |= isConfigurationChanged(vvtOffsets[camIndex]);
	}

	for (size_t i = 0; i < efi::size(engineConfiguration->triggerGapOverrideFrom); i++) {
		changed |= isConfigurationChanged(triggerGapOverrideFrom[i]);
		changed |= isConfigurationChanged(triggerGapOverrideTo[i]);
	}

	for (size_t i = 0; i < efi::size(engineConfiguration->triggerInputPins); i++) {
		changed |= isConfigurationChanged(triggerInputPins[i]);
	}

	for (size_t i = 0; i < efi::size(engineConfiguration->vvtMode); i++) {
		changed |= isConfigurationChanged(vvtMode[i]);
	}

	changed |= isConfigurationChanged(trigger.type);
	changed |= isConfigurationChanged(skippedWheelOnCam);
	changed |= isConfigurationChanged(twoStroke);
	changed |= isConfigurationChanged(globalTriggerAngleOffset);
	changed |= isConfigurationChanged(trigger.customTotalToothCount);
	changed |= isConfigurationChanged(trigger.customSkippedToothCount);
	changed |= isConfigurationChanged(overrideTriggerGaps);

	if (changed) {
#if EFI_ENGINE_CONTROL
		engine->updateTriggerWaveform();
#endif
	}
	// we do not want to miss two updates in a row
	getTriggerCentral()->triggerConfigChangedOnLastConfigurationChange |= changed;
}

static void
initVvtShape(TriggerWaveform& shape, const TriggerConfiguration& triggerConfig, TriggerDecoderBase& initState) {
	shape.initializeTriggerWaveform(FOUR_STROKE_CAM_SENSOR, triggerConfig);
	shape.initializeSyncPoint(initState, triggerConfig);
}

/**
 * Calculate 'shape.triggerShapeSynchPointIndex' value using 'TriggerDecoderBase *state'
 */
static void calculateTriggerSynchPoint(
		const PrimaryTriggerConfiguration& primaryTriggerConfiguration,
		TriggerWaveform& shape,
		TriggerDecoderBase& initState) {

	shape.initializeSyncPoint(initState, primaryTriggerConfiguration);

	// TriggerWaveform::addEvent has already checked the shape fits its capacity for one revolution, but
	// the per-cycle arrays are indexed across the whole engine cycle
	if (shape.getLength() > TRIGGER_CYCLE_MAX_EVENTS) {
		firmwareError(
				ObdCode::CUSTOM_ERR_TRIGGER_WAVEFORM_TOO_LONG,
				"Trigger cycle length above maximum: %d",
				shape.getLength());
		shape.setShapeDefinitionError(true);
		return;
	}

	if (shape.getSize() == 0) {
		firmwareError(ObdCode::CUSTOM_ERR_TRIGGER_ZERO, "triggerShape size is zero");
	}
}

TriggerDecoderBase initState("init");

void TriggerCentral::updateWaveform() {
	// Re-read config in case it's changed
	primaryTriggerConfiguration.update();
	for (int camIndex = 0; camIndex < CAMS_PER_BANK; camIndex++) {
		vvtTriggerConfiguration[camIndex].update();
	}

	triggerShape.initializeTriggerWaveform(lookupOperationMode(), primaryTriggerConfiguration);

	/**
	 * this is only useful while troubleshooting a new trigger shape in the field
	 * in very VERY rare circumstances
	 */
	if (engineConfiguration->overrideTriggerGaps) {
		int gapIndex = 0;

		// copy however many the user wants
		for (; gapIndex < engineConfiguration->gapTrackingLengthOverride; gapIndex++) {
			float gapOverrideFrom = engineConfiguration->triggerGapOverrideFrom[gapIndex];
			float gapOverrideTo = engineConfiguration->triggerGapOverrideTo[gapIndex];
			TRIGGER_WAVEFORM(setTriggerSynchronizationGap3(/*gapIndex*/ gapIndex, gapOverrideFrom, gapOverrideTo));
		}

		// fill the remainder with the default gaps
		for (; gapIndex < GAP_TRACKING_LENGTH; gapIndex++) {
			triggerShape.syncronizationRatioFrom[gapIndex] = NAN;
			triggerShape.syncronizationRatioTo[gapIndex] = NAN;
		}
	}

	if (!triggerShape.shapeDefinitionError) {
		int length = triggerShape.getLength();
		engineCycleEventCount = length;

		efiAssertVoid(ObdCode::CUSTOM_SHAPE_LEN_ZERO, length > 0, "shapeLength=0");

		triggerErrorDetection.clear();

		/**
		 * 'initState' instance of TriggerDecoderBase is used only to initialize 'this' TriggerWaveform instance
		 * #192 BUG real hardware trigger events could be coming even while we are initializing trigger
		 */
		calculateTriggerSynchPoint(primaryTriggerConfiguration, triggerShape, initState);
	}

	bool primaryNeedsDisambiguation = engine->triggerCentral.triggerShape.needsDisambiguation();

	// If we already don't need disambiguation, we can expect it (immediately)
	bool expectDisambiguation = !primaryNeedsDisambiguation;

	for (int camIndex = 0; camIndex < CAMS_PER_BANK; camIndex++) {
		auto& cfg = vvtTriggerConfiguration[camIndex];
		if (cfg.getVvtMode() != VVT_INACTIVE) {
			if (cfg.needsTriggerDecoder()) {
				initVvtShape(vvtShape[camIndex], cfg, initState);
			}

			for (int bankIndex = 0; bankIndex < BANKS_COUNT; bankIndex++) {
				int inputIndex = bankIndex * CAMS_PER_BANK + camIndex;

				// If we have cam inputs, we can expect trigger disambiguation later.
				// If no cam inputs are set, we can run in crank-only mode
				if (isBrainPinValid(engineConfiguration->camInputs[inputIndex])) {
					expectDisambiguation = true;
				}
			}
		}
	}

	// This is not the right place for this, but further refactoring has to happen before it can get moved.
	triggerState.setNeedsDisambiguation(primaryNeedsDisambiguation, expectDisambiguation);
}

/**
 * @returns true if configuration just changed, and if that change has affected trigger
 */
bool TriggerCentral::checkIfTriggerConfigChanged() {
	// we want to make sure that configuration has changed AND that change has changed trigger specifically
	bool result = triggerVersion.isOld(engine->getGlobalConfigurationVersion()) &&
				  triggerConfigChangedOnLastConfigurationChange;
	triggerConfigChangedOnLastConfigurationChange =
			false; // whoever has called the method is supposed to react to changes
	return result;
}

#if EFI_UNIT_TEST
bool TriggerCentral::isTriggerConfigChanged() {
	return triggerConfigChangedOnLastConfigurationChange;
}
#endif // EFI_UNIT_TEST

void validateTriggerInputs() {
	if (!isBrainPinValid(engineConfiguration->triggerInputPins[0]) &&
		isBrainPinValid(engineConfiguration->triggerInputPins[1])) {
		firmwareError("First trigger channel is missing");
	}

	if (!isBrainPinValid(engineConfiguration->camInputs[0]) && isBrainPinValid(engineConfiguration->camInputs[2])) {
		firmwareError("First bank cam input is required if second bank specified");
	}
}

void initTriggerCentral() {

#if EFI_ENGINE_SNIFFER
	initWaveChart(&waveChart);
#endif /* EFI_ENGINE_SNIFFER */

#if EFI_PROD_CODE || EFI_SIMULATOR
	addConsoleAction(CMD_TRIGGERINFO, triggerInfo);
	addConsoleAction("trigger_shape_info", triggerShapeInfo);
	addConsoleAction("reset_trigger", resetRunningTriggerCounters);
#endif // EFI_PROD_CODE || EFI_SIMULATOR
}

/**
 * @return TRUE is something is wrong with trigger decoding
 */
bool TriggerCentral::isTriggerDecoderError() {
	return triggerErrorDetection.sum(6) > 4;
}

#endif // EFI_SHAFT_POSITION_INPUT
