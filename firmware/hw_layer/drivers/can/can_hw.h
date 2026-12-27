/**
 * @file	can_hw.h
 *
 * @date Dec 11, 2013
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

#include "efifeatures.h"

// Configuration sequence step, see config_steps.cpp. A burn restarts only the bus whose settings changed. Frames sent
// on it meanwhile are dropped.
void stopCan();
void startCan(bool isStartup);

void setCanType(int type);
void setCanVss(int type);

#if EFI_CAN_SUPPORT
const CANConfig* findCanConfig(can_baudrate_e rate);

bool getIsCanEnabled();
#endif /* EFI_CAN_SUPPORT */
