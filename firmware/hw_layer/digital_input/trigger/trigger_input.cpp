/*
 * @file	trigger_input.cpp
 *
 * @date Nov 11, 2019
 * @author Andrey Belomutskiy, (c) 2012-2021
 */

#include "pch.h"
#include "trigger_input.h"

#if (EFI_SHAFT_POSITION_INPUT) || defined(__DOXYGEN__)

bool extiTriggerTurnOnInputPin(const char* msg, int index, bool isTriggerShaft);
void extiTriggerTurnOffInputPin(brain_pin_e brainPin);

// The pin each input has turned on, or Unassigned: a burn compares the configuration with these, so it only touches
// an input whose pin changed
static_assert(Gpio::Unassigned == static_cast<brain_pin_e>(0));
static brain_pin_e shaftPins[TRIGGER_INPUT_PIN_COUNT];
static brain_pin_e camPins[CAM_INPUTS_COUNT];

static const char* const shaftNames[] = {"Trigger #1", "Trigger #2", "Trigger #3"};
static const char* const camNames[] = {"Cam B1I", "Cam B1E", "Cam B2I", "Cam B2E"};
static_assert(efi::size(shaftNames) >= TRIGGER_INPUT_PIN_COUNT);
static_assert(efi::size(camNames) >= CAM_INPUTS_COUNT);

static void stopInput(brain_pin_e& held, brain_pin_e wanted) {
	if (!isBrainPinValid(held) || held == wanted) {
		return;
	}

#if EFI_PROD_CODE
	extiTriggerTurnOffInputPin(held);
#endif

	held = Gpio::Unassigned;
}

static void startInput(brain_pin_e& held, brain_pin_e wanted, const char* msg, int index, bool isTriggerShaft) {
	if (!isBrainPinValid(wanted) || held == wanted) {
		return;
	}

#if EFI_PROD_CODE
	if (!extiTriggerTurnOnInputPin(msg, index, isTriggerShaft)) {
		firmwareError(ObdCode::CUSTOM_ERR_NOT_INPUT_PIN, "%s: Not input pin %s", msg, hwPortname(wanted));
		return;
	}
#else
	(void)msg;
	(void)index;
	(void)isTriggerShaft;
#endif

	held = wanted;
}

void stopTriggerInputs(const engine_configuration_s* /*prev*/) {
	for (int i = 0; i < TRIGGER_INPUT_PIN_COUNT; i++) {
		stopInput(shaftPins[i], engineConfiguration->triggerInputPins[i]);
	}

	for (int i = 0; i < CAM_INPUTS_COUNT; i++) {
		stopInput(camPins[i], engineConfiguration->camInputs[i]);
	}
}

void startTriggerInputs(const engine_configuration_s* /*prev*/) {
	validateTriggerInputs();

	if (hasFirmwareError()) {
		return;
	}

	for (int i = 0; i < TRIGGER_INPUT_PIN_COUNT; i++) {
		startInput(shaftPins[i], engineConfiguration->triggerInputPins[i], shaftNames[i], i, true);
	}

	for (int i = 0; i < CAM_INPUTS_COUNT; i++) {
		startInput(camPins[i], engineConfiguration->camInputs[i], camNames[i], i, false);
	}
}

#if EFI_UNIT_TEST
brain_pin_e getTriggerInputPin(int index, bool isTriggerShaft) {
	return isTriggerShaft ? shaftPins[index] : camPins[index];
}
#endif

#endif /* EFI_SHAFT_POSITION_INPUT */
