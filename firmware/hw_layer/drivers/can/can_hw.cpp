/**
 * @file	can_hw.cpp
 * @brief	CAN bus low level code
 *
 * todo: this file should be split into two - one for CAN transport level ONLY and
 * another one with actual messages
 *
 * @see can_verbose.cpp for higher level logic
 * @see obd2.cpp for OBD-II messages via CAN
 *
 * @date Dec 11, 2013
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#if EFI_CAN_SUPPORT

#include "can.h"
#include "can_hw.h"
#include "can_msg_tx.h"
#include "string.h"
#include "mpu_util.h"

class CanRead final : protected ThreadController<768> {
public:
	CanRead(CanBusIndex index)
		: ThreadController("CAN RX", PRIO_CAN_RX)
		, m_index(index) {}

	// Receive from this device from now on, or from nothing (nullptr). On return the thread no longer uses the previous
	// device, though it may still be waiting on it until canStop() wakes it.
	void setDevice(CANDriver* device) {
		{
			chibios_rt::CriticalSectionLocker csl;
			m_device = device;

			if (device) {
				chThdResumeS(&m_waitingForDevice, MSG_OK);
			}
		}

		if (device) {
			// Does nothing if it already runs
			ThreadController::startThread();
		}
	}

	void ThreadTask() override {
		while (true) {
			receive();

			// Process the message
			engine->outputChannels.canReadCounter++;

			processCanRxMessage(m_index, m_buffer, getTimeNowNt());
		}
	}

private:
	// Block until we get a message
	void receive() {
		// Like canReceiveTimeout(), but looks at m_device again after every wait, without letting go of the lock in
		// between: a burn may have stopped the device, or moved this bus to another one, in the meantime.
		chibios_rt::CriticalSectionLocker csl;

		while (true) {
			if (!m_device) {
				chThdSuspendS(&m_waitingForDevice);
			} else if (!canTryReceiveI(m_device, CAN_ANY_MAILBOX, &m_buffer)) {
				return;
			} else {
				osalThreadEnqueueTimeoutS(&m_device->rxqueue, TIME_INFINITE);
			}
		}
	}

	const CanBusIndex m_index;
	CANRxFrame m_buffer;
	CANDriver* m_device = nullptr;
	thread_reference_t m_waitingForDevice = nullptr;
};

CCM_OPTIONAL static CanRead canRead1(CanBusIndex::Bus0);
CCM_OPTIONAL static CanRead canRead2(CanBusIndex::Bus1);
CCM_OPTIONAL static CanWrite canWrite0(CanBusIndex::Bus0);
CCM_OPTIONAL static CanWrite canWrite1(CanBusIndex::Bus1);

static void canInfo() {
	if (!getIsCanEnabled()) {
		efiPrintf("CAN is not enabled");
		return;
	}

	efiPrintf(
			"CAN1 TX %s %s",
			hwPortname(engineConfiguration->canTxPin),
			getCan_baudrate_e(engineConfiguration->canBaudRate));
	efiPrintf("CAN1 RX %s", hwPortname(engineConfiguration->canRxPin));

	efiPrintf(
			"CAN2 TX %s %s",
			hwPortname(engineConfiguration->can2TxPin),
			getCan_baudrate_e(engineConfiguration->can2BaudRate));
	efiPrintf("CAN2 RX %s", hwPortname(engineConfiguration->can2RxPin));

	efiPrintf(
			"type=%d canReadEnabled=%s canWriteEnabled=%s period=%d",
			engineConfiguration->canNbcType,
			boolToString(engineConfiguration->canReadEnabled),
			boolToString(engineConfiguration->canWriteEnabled),
			engineConfiguration->canSleepPeriodMs);

	efiPrintf(
			"CAN rx_cnt=%d/tx_ok=%d/tx_not_ok=%d",
			engine->outputChannels.canReadCounter,
			engine->outputChannels.canWriteOk,
			engine->outputChannels.canWriteNotOk);
}

void setCanType(int type) {
	engineConfiguration->canNbcType = (can_nbc_e)type;
	canInfo();
}

// What one bus is started with
struct CanBusConfig {
	Gpio txPin;
	Gpio rxPin;
	can_baudrate_e baudRate;
	bool readEnabled;
	bool writeEnabled;

	bool operator==(const CanBusConfig&) const = default;

	// As configured now
	static CanBusConfig current(CanBusIndex index) {
		bool isBus0 = index == CanBusIndex::Bus0;

		return {
				isBus0 ? engineConfiguration->canTxPin : engineConfiguration->can2TxPin,
				isBus0 ? engineConfiguration->canRxPin : engineConfiguration->can2RxPin,
				isBus0 ? engineConfiguration->canBaudRate : engineConfiguration->can2BaudRate,
				engineConfiguration->canReadEnabled,
				engineConfiguration->canWriteEnabled,
		};
	}
};

// One CAN bus: the peripheral, its pins and its threads. The threads are never stopped, they just have nothing to do
// while their bus is stopped.
class CanBus {
public:
	CanBus(CanBusIndex index, CanRead& read, CanWrite& write)
		: m_index(index)
		, m_read(read)
		, m_write(write) {}

	bool isRunning() const {
		return m_device != nullptr;
	}

	void stopIfChanged() {
		if (!isRunning() || m_config == CanBusConfig::current(m_index)) {
			return;
		}

		// Nobody uses the device after this
		m_write.setEnabled(false);
		m_read.setDevice(nullptr);
		CanTxMessage::pauseBus(m_index);

		stopCanDevice(m_device);
		m_device = nullptr;

#ifdef EFI_CAN_TX_AF
		efiSetPadUnused(m_config.txPin);
		efiSetPadUnused(m_config.rxPin);
#endif // EFI_CAN_TX_AF
	}

	void startIfStopped(const CanBus& otherBus) {
		if (isRunning()) {
			// Nothing about it changed
			return;
		}

		m_config = CanBusConfig::current(m_index);
		m_device = startDevice(otherBus);

		// Even without a device: then sending on this bus is a configuration problem, and says so
		CanTxMessage::setDevice(m_index, m_device);

		if (!m_device) {
			return;
		}

		if (m_config.writeEnabled) {
			m_write.setEnabled(true);
			// Does nothing if it already runs
			m_write.startThread();
		}

		if (m_config.readEnabled) {
			m_read.setDevice(m_device);
		}
	}

private:
	CANDriver* startDevice(const CanBus& otherBus) const {
		if (!m_config.readEnabled && !m_config.writeEnabled) {
			// No CAN features enabled
			return nullptr;
		}

		// Determine the physical CAN peripheral based on selected pins. Raises an error itself if they're invalid.
		auto device = detectCanDevice(m_config.rxPin, m_config.txPin);
		if (!device) {
			return nullptr;
		}

		if (device == otherBus.m_device) {
			firmwareError("CAN pins must be set to different devices");
			return nullptr;
		}

		canStart(device, findCanConfig(m_config.baudRate));

#ifdef EFI_CAN_TX_AF
		bool isBus0 = m_index == CanBusIndex::Bus0;
		efiSetPadMode(isBus0 ? "CAN TX" : "CAN2 TX", m_config.txPin, PAL_MODE_ALTERNATE(EFI_CAN_TX_AF));
		efiSetPadMode(isBus0 ? "CAN RX" : "CAN2 RX", m_config.rxPin, PAL_MODE_ALTERNATE(EFI_CAN_RX_AF));
#endif // EFI_CAN_TX_AF

		return device;
	}

	const CanBusIndex m_index;
	CanRead& m_read;
	CanWrite& m_write;

	// What it runs with, if it does
	CANDriver* m_device = nullptr;
	CanBusConfig m_config = {};
};

static CanBus canBus0(CanBusIndex::Bus0, canRead1, canWrite0);
static CanBus canBus1(CanBusIndex::Bus1, canRead2, canWrite1);

void stopCan() {
	canBus0.stopIfChanged();
	canBus1.stopIfChanged();
}

void startCan(bool isStartup) {
	if (isStartup) {
		addConsoleAction("caninfo", canInfo);
	}

	canBus0.startIfStopped(canBus1);
	canBus1.startIfStopped(canBus0);
}

bool getIsCanEnabled() {
	return canBus0.isRunning() || canBus1.isRunning();
}

#endif /* EFI_CAN_SUPPORT */
