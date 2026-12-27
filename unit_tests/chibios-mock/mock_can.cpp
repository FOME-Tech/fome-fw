/**
 * @file mock_can.cpp
 */

#include "pch.h"

#include "hal.h"
#include "mpu_util.h"

#include <stdexcept>

CANDriver CAND1;
CANDriver CAND2;

static ICanTransmitMock* txHandler = nullptr;

void setCanTxMockHandler(ICanTransmitMock* handler) {
	txHandler = handler;
}

static void check(bool condition, const char* message) {
	if (!condition) {
		throw std::logic_error(message);
	}
}

void canStart(CANDriver* driver, const CANConfig* canConfig) {
	check(driver->state == CAN_STOP, "canStart: already started");

	driver->state = CAN_READY;
	driver->config = canConfig;
	driver->startCount++;
	driver->sent.clear();
}

void canStop(CANDriver* driver) {
	check(driver->state == CAN_STOP || driver->state == CAN_READY, "canStop: invalid state");

	driver->state = CAN_STOP;
	driver->config = nullptr;
}

bool canTryTransmitI(CANDriver* driver, canmbx_t, const CANTxFrame* frame) {
	check(driver->state == CAN_READY, "canTryTransmitI: not started");

	if (driver->txFull) {
		return true;
	}

	driver->sent.push_back(*frame);

	if (txHandler) {
		const auto& d = frame->data8;
		txHandler->onTx(frame->SID, frame->DLC, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]);
	}

	return false;
}

bool canTryReceiveI(CANDriver* driver, canmbx_t, CANRxFrame*) {
	check(driver->state == CAN_READY, "canTryReceiveI: not started");

	return true;
}

CANDriver* detectCanDevice(brain_pin_e pinRx, brain_pin_e pinTx) {
	if (pinRx == Gpio::Unassigned && pinTx == Gpio::Unassigned) {
		return nullptr;
	}

	if (pinRx == Gpio::D0 && pinTx == Gpio::D1) {
		return &CAND1;
	}

	if (pinRx == Gpio::B12 && pinTx == Gpio::B13) {
		return &CAND2;
	}

	firmwareError("invalid CAN pins tx %s and rx %s", hwPortname(pinTx), hwPortname(pinRx));
	return nullptr;
}
