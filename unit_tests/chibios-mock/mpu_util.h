/**
 * @file mpu_util.h
 *
 * What the real one (hw_layer/ports/mpu_util.h) has that the unit tests need
 */

#pragma once

#include "hal.h"

#define EFI_CAN_RX_AF 9
#define EFI_CAN_TX_AF 9

// Wired like Atlas and Proteus: CAND1 is on D0/D1, and CAND2 on B12/B13
CANDriver* detectCanDevice(brain_pin_e pinRx, brain_pin_e pinTx);

inline void stopCanDevice(CANDriver* device) {
	canStop(device);
}
