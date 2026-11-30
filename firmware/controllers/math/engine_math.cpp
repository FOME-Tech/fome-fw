/**
 * @file	engine_math.cpp
 * @brief
 *
 * @date Jul 13, 2013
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

#include "event_registry.h"
#include "fuel_math.h"
#include "gppwm_channel.h"
#include "firing_order.h"

floatms_t getEngineCycleDuration(float rpm) {
	return getCrankshaftRevolutionTimeMs(rpm) * (getEngineRotationState()->getOperationMode() == TWO_STROKE ? 1 : 2);
}

/**
 * @return number of milliseconds in one crank shaft revolution
 */
floatms_t getCrankshaftRevolutionTimeMs(float rpm) {
	if (rpm == 0) {
		return NAN;
	}
	return 360 * getOneDegreeTimeMs(rpm);
}

float getFuelingLoad() {
	return getEngineState()->fuelingLoad;
}

float getIgnitionLoad() {
	return getEngineState()->ignitionLoad;
}

/**
 * see also setConstantDwell
 */
void setSingleCoilDwell() {
	for (int i = 0; i < DWELL_CURVE_SIZE; i++) {
		config->sparkDwellRpmBins[i] = (i + 1) * 50;
		config->sparkDwellValues[i] = 4;
	}

	config->sparkDwellRpmBins[5] = 500;
	config->sparkDwellValues[5] = 4;

	config->sparkDwellRpmBins[6] = 4500;
	config->sparkDwellValues[6] = 4;

	config->sparkDwellRpmBins[7] = 12500;
	config->sparkDwellValues[7] = 0;
}

/**
 * @return IM_WASTED_SPARK if in SPINNING mode and IM_INDIVIDUAL_COILS setting
 * @return engineConfiguration->ignitionMode otherwise
 */
ignition_mode_e getCurrentIgnitionMode() {
	ignition_mode_e ignitionMode = engineConfiguration->ignitionMode;
#if EFI_SHAFT_POSITION_INPUT
	// In spin-up cranking mode we don't have full phase sync info yet, so wasted spark mode is better
	if (ignitionMode == IM_INDIVIDUAL_COILS) {
		bool missingPhaseInfoForSequential = !engine->triggerCentral.triggerState.hasSynchronizedPhase();

		if (engine->rpmCalculator.isSpinningUp() || missingPhaseInfoForSequential) {
			ignitionMode = IM_WASTED_SPARK;
		}
	}
#endif /* EFI_SHAFT_POSITION_INPUT */
	return ignitionMode;
}

#if EFI_ENGINE_CONTROL

static void updateCylinders() {
	// Update valid cylinders with their position in the firing order
	uint16_t cylinderUpdateMask = 0;
	for (size_t i = 0; i < engine->engineState.cylinderCount; i++) {
		auto cylinderNumber = getCylinderNumberAtIndex(i);

		engine->cylinders[cylinderNumber].updateCylinderNumber(i, cylinderNumber);

		auto mask = 1 << cylinderNumber;
		// Assert that this cylinder was not configured yet
		efiAssertVoid(ObdCode::OBD_PCM_Processor_Fault, (cylinderUpdateMask & mask) == 0, "cylinder update err");
		cylinderUpdateMask |= mask;
	}

	// Assert that all cylinders were configured
	uint16_t expectedMask = (1 << (engine->engineState.cylinderCount)) - 1;
	efiAssertVoid(ObdCode::OBD_PCM_Processor_Fault, cylinderUpdateMask == expectedMask, "cylinder update err");

	// Invalidate the remaining cylinders
	for (size_t i = engine->engineState.cylinderCount; i < efi::size(engine->cylinders); i++) {
		engine->cylinders[i].invalidCylinder();
	}
}

/**
 * This heavy method is only invoked in case of a configuration change or initialization.
 */
void prepareOutputSignals() {
	auto operationMode = getEngineRotationState()->getOperationMode();
	getEngineState()->engineCycle = getEngineCycle(operationMode);

	// Cylinder count is derived from the firing order - cache it for cheap access everywhere else.
	getEngineState()->cylinderCount = getFiringOrderLength();

	bool isOddFire = false;
	for (size_t i = 0; i < engine->engineState.cylinderCount; i++) {
		if (engineConfiguration->timing_offset_cylinder[i] != 0) {
			isOddFire = true;
			break;
		}
	}

	updateCylinders();

	// Use odd fire wasted spark logic if not two stroke, and an odd fire or odd cylinder # engine.
	// Skip when the user has paired wasted spark hardware: that path relies on cam sync and the
	// standard wasted-spark output mask, not the +360 re-fire trick.
	getEngineState()->useOddFireWastedSpark = operationMode != TWO_STROKE &&
											  !engineConfiguration->pairedOddFireWastedSpark &&
											  (isOddFire | (engine->engineState.cylinderCount % 2 == 1));

#if EFI_SHAFT_POSITION_INPUT
	engine->triggerCentral.prepareTriggerShape();
#endif // EFI_SHAFT_POSITION_INPUT

	// Fuel and ignition schedules may now be completely wrong, force a rebuild. The ignition events
	// are only rebuilt when not ready, and a higher cylinder count would otherwise use elements that
	// were never set up.
	engine->injectionEvents.invalidate();
	engine->ignitionEvents.isReady = false;
}

// The settings the trigger shape is built from (TriggerCentral::updateWaveform()), plus the ones that change
// what a running engine has to recompute for it (the cam and TDC offsets)
struct TriggerShapeSettings {
	trigger_config_s trigger;
	decltype(engine_configuration_s::camInputs) camInputs;
	decltype(engine_configuration_s::vvtOffsets) vvtOffsets;
	decltype(engine_configuration_s::triggerGapOverrideFrom) triggerGapOverrideFrom;
	decltype(engine_configuration_s::triggerGapOverrideTo) triggerGapOverrideTo;
	decltype(engine_configuration_s::triggerInputPins) triggerInputPins;
	decltype(engine_configuration_s::vvtMode) vvtMode;
	angle_t globalTriggerAngleOffset;
	int8_t gapTrackingLengthOverride;
	bool twoStroke;
	bool skippedWheelOnCam;
	bool overrideTriggerGaps;
};

// The settings the cylinder layout is built from (prepareOutputSignals()), other than the trigger's
struct CylinderLayoutSettings {
	decltype(engine_configuration_s::timing_offset_cylinder) timing_offset_cylinder;
	firing_order_e firingOrder;
	bool pairedOddFireWastedSpark;
};

// These are compared with memcmp, so each is zeroed first: padding included
static void readSettings(TriggerShapeSettings& s) {
	efi::clear(s);
	s.trigger = engineConfiguration->trigger;
	copyArray(s.camInputs, engineConfiguration->camInputs);
	copyArray(s.vvtOffsets, engineConfiguration->vvtOffsets);
	copyArray(s.triggerGapOverrideFrom, engineConfiguration->triggerGapOverrideFrom);
	copyArray(s.triggerGapOverrideTo, engineConfiguration->triggerGapOverrideTo);
	copyArray(s.triggerInputPins, engineConfiguration->triggerInputPins);
	copyArray(s.vvtMode, engineConfiguration->vvtMode);
	s.globalTriggerAngleOffset = engineConfiguration->globalTriggerAngleOffset;
	s.gapTrackingLengthOverride = engineConfiguration->gapTrackingLengthOverride;
	s.twoStroke = engineConfiguration->twoStroke;
	s.skippedWheelOnCam = engineConfiguration->skippedWheelOnCam;
	s.overrideTriggerGaps = engineConfiguration->overrideTriggerGaps;
}

static void readSettings(CylinderLayoutSettings& s) {
	efi::clear(s);
	copyArray(s.timing_offset_cylinder, engineConfiguration->timing_offset_cylinder);
	s.firingOrder = engineConfiguration->firingOrder;
	s.pairedOddFireWastedSpark = engineConfiguration->pairedOddFireWastedSpark;
}

// Reads the settings into 'applied', and returns whether they differ from what was there
template <typename T>
static bool followSettings(T& applied) {
	static T current;
	readSettings(current);

	bool changed = memcmp(&applied, &current, sizeof(T)) != 0;
	memcpy(&applied, &current, sizeof(T));
	return changed;
}

void startEngineLayout(const engine_configuration_s* prev) {
	// Static storage, so zeroed padding included
	static TriggerShapeSettings appliedShape;
	static CylinderLayoutSettings appliedLayout;

	bool isStartup = !prev;
	bool shapeChanged = followSettings(appliedShape);
	bool layoutChanged = followSettings(appliedLayout);

	if (isStartup || shapeChanged) {
		// Lays out the cylinders as well
		engine->updateTriggerWaveform();

#if EFI_SHAFT_POSITION_INPUT
		if (!isStartup) {
			// Fuel and ignition schedules are rebuilt for the new shape at the next engine cycle
			getTriggerCentral()->triggerConfigChangedOnLastConfigurationChange = true;
		}
#endif // EFI_SHAFT_POSITION_INPUT
	} else if (layoutChanged) {
		// Same locking as Engine::updateTriggerWaveform, the trigger may be running
		chibios_rt::CriticalSectionLocker csl;

		prepareOutputSignals();
	}
}

void OneCylinder::updateCylinderNumber(uint8_t index, uint8_t cylinderNumber) {
	m_cylinderIndex = index;
	m_cylinderNumber = cylinderNumber;

	// base = position of this cylinder in the firing order.
	// We get a cylinder every n-th of an engine cycle where N is the number of cylinders
	m_baseAngleOffset = engine->engineState.engineCycle * index / engine->engineState.cylinderCount;

	m_valid = true;
}

void OneCylinder::invalidCylinder() {
	m_valid = false;
}

angle_t OneCylinder::getAngleOffset() const {
	if (!m_valid) {
		return 0;
	}

	// Plus or minus any adjustment if this is an odd-fire engine
	auto adjustment = engineConfiguration->timing_offset_cylinder[m_cylinderNumber];

	auto result = m_baseAngleOffset + adjustment;

	assertAngleRange(result, "getAngleOffset", ObdCode::CUSTOM_ERR_CYL_ANGLE);

	return result;
}

void setTimingRpmBin(float from, float to) {
	setRpmBin(config->ignitionRpmBins, IGN_RPM_COUNT, from, to);
}

/**
 * this method sets algorithm and ignition table scale
 */
void setAlgorithm(engine_load_mode_e algo) {
	engineConfiguration->fuelAlgorithm = algo;
}

void setFlatInjectorLag(float value) {
	setArrayValues(engineConfiguration->injector.battLagCorr, value);
}

BlendResult calculateBlend(const blend_table_s& cfg, float rpm, float load) {
	// If set to 0, skip the math as its disabled
	if (cfg.blendParameter == GPPWM_Zero) {
		return {0, 0, 0, 0};
	}

	auto value = readGppwmChannel(cfg.blendParameter);

	if (!value) {
		return {0, 0, 0, 0};
	}

	// Override Y axis value (if necessary)
	if (cfg.yAxisOverride != GPPWM_Zero) {
		// TODO: is this value_or(0) correct or even reasonable?
		load = readGppwmChannel(cfg.yAxisOverride).value_or(0);
	}

	float tableValue = interpolate3d(cfg.table, cfg.loadBins, load, cfg.rpmBins, rpm);

	float blendFactor = interpolate2d(value.Value, cfg.blendBins, cfg.blendValues);

	return {value.Value, blendFactor, 0.01f * blendFactor * tableValue, load};
}

#endif /* EFI_ENGINE_CONTROL */
