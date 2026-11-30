/**
 * @file	trigger_input.h
 * @brief	Position sensor hardware layer
 *
 * @date Dec 30, 2012
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

#include "trigger_structure.h"
#include "trigger_central.h"

void stopTriggerInputs();
void startTriggerInputs(bool isStartup);

#if EFI_UNIT_TEST
// The pin an input has turned on, or Unassigned
brain_pin_e getTriggerInputPin(int index, bool isTriggerShaft);
#endif

void onTriggerChanged(efitick_t stamp, bool isPrimary, bool isRising);
