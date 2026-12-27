/**
 * @file mock_can.h
 *
 * Stands in for the ChibiOS CAN driver, so the firmware's own CAN code runs in the unit tests. Same API, and as strict
 * about the driver's state as the real one (a failed check there halts the ECU, here it throws).
 *
 * There's no bus: each driver keeps the frames it was given to send.
 */

#pragma once

#define HAL_USE_CAN 1

// The frame types
#include "can_mocks.h"

#include <vector>

typedef enum {
	CAN_UNINIT = 0,
	CAN_STOP = 1,
	CAN_READY = 3,
} canstate_t;

// Empty: findCanConfig() returns a different one for each bitrate
struct CANConfig {};

struct CANDriver {
	canstate_t state = CAN_STOP;
	const CANConfig* config = nullptr;
	threads_queue_t txqueue;
	threads_queue_t rxqueue;

	// For tests

	// How many times it was started, ever
	int startCount = 0;
	// Nothing on the bus acknowledges frames, so they can't be sent
	bool txFull = false;
	// Sent since it was last started
	std::vector<CANTxFrame> sent;
};

extern CANDriver CAND1;
extern CANDriver CAND2;

void canStart(CANDriver* driver, const CANConfig* config);
void canStop(CANDriver* driver);
// Returns true if it couldn't
bool canTryTransmitI(CANDriver* driver, canmbx_t mailbox, const CANTxFrame* frame);
// Always true: nothing is ever received
bool canTryReceiveI(CANDriver* driver, canmbx_t mailbox, CANRxFrame* frame);

// Sees every frame sent on either driver
struct ICanTransmitMock {
	virtual void
	onTx(uint32_t id,
		 uint8_t dlc,
		 uint8_t d0,
		 uint8_t d1,
		 uint8_t d2,
		 uint8_t d3,
		 uint8_t d4,
		 uint8_t d5,
		 uint8_t d6,
		 uint8_t d7) = 0;
};

void setCanTxMockHandler(ICanTransmitMock* handler);
