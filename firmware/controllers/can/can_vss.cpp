/**
 * @file	can_vss.cpp
 *
 * This file handles incoming vss values from can.
 *
 * @date Apr 19, 2020
 * @author Alex Miculescu, (c) 2020
 */

#include "pch.h"

#if EFI_CAN_SUPPORT
#include "can.h"
#include "rate_sensor.h"

static bool isInit = false;

static int getTwoBytesLsb(const CANRxFrame& frame, int index) {
	uint8_t low = frame.data8[index];
	uint8_t high = frame.data8[index + 1] & 0x0F;
	return low | (high << 8);
}

// Extract an unaligned 12-bit little-endian (Intel) unsigned value starting at the given bit offset.
static uint16_t get12Bit_intel(const CANRxFrame& frame, int startBit) {
	int byteIndex = startBit / 8;
	int bitShift = startBit % 8;
	return ((frame.data8[byteIndex] | (frame.data8[byteIndex + 1] << 8)) >> bitShift) & 0x0FFF;
}

/* Module specific processing functions */
/* source: http://z4evconversion.blogspot.com/2016/07/completely-forgot-but-it-does-live-on.html */
expected<float> processBMW_e46(const CANRxFrame& frame) {
	// BMW e46 ABS Message
	if (CAN_SID(frame) != 0x1F0) {
		return unexpected;
	}

	// average the rear wheels since those are the driven ones (more accurate gear detection!)
	uint16_t left = getTwoBytesLsb(frame, 4);
	uint16_t right = getTwoBytesLsb(frame, 6);

	return (left + right) / (16 * 2);
}

expected<float> processBMW_e90Vss(const CANRxFrame& frame) {
	// BMW E90 ABS speed frame (not wheel speeds, vehicle speed)
	if (CAN_SID(frame) != 0x1A0) {
		return unexpected;
	}

	// DriveDirection, bits 12-14: 7 means the speed signal is invalid
	if (((frame.data8[1] >> 4) & 0x07) == 0x07) {
		return unexpected;
	}

	// VehicleSpeed, bits 0-11, 0.1 kph per LSB. The module clamps it to 300kph, anything above
	// that (ie 0xFFF) isn't a real speed.
	uint16_t vVeh = get12Bit_intel(frame, 0);
	if (vVeh > 3000) {
		return unexpected;
	}

	return 0.1f * vVeh;
}

expected<float> processW202(const CANRxFrame& frame) {
	// W202 C180 ABS signal
	if (CAN_SID(frame) != 0x0200) {
		return unexpected;
	}

	uint16_t tmp = (frame.data8[2] << 8);
	tmp |= frame.data8[3];
	return tmp * 0.0625;
}

/* Continental/AUMOVIO MK 100 UHP ABS module */
#define UHP_01_CANID 0x340 // wheel speeds and vehicle speed
#define UHP_04_CANID 0x342 // brake pressures and pedal state

/* Speeds are 12 bit, 0.1 kph per LSB.  0xFFF is invalid for a wheel speed, and the vehicle
 * speed additionally reserves 0xFFD (undervoltage) and 0xFFE (initializing). */
#define UHP_SPEED_QUANT 0.1f

expected<float> processMk100UhpVss(const CANRxFrame& frame) {
	if (CAN_SID(frame) != UHP_01_CANID) {
		return unexpected;
	}

	// bit 63: UHP_v_ref_Qf, set means the vehicle speed isn't usable
	if (frame.data8[7] & 0x80) {
		return unexpected;
	}

	// UHP_v_ref, bits 48-59
	uint16_t vRef = get12Bit_intel(frame, 48);
	if (vRef >= 0xFFD) {
		return unexpected;
	}

	return vRef * UHP_SPEED_QUANT;
}

/* End of specific processing functions */

expected<float> tryDecodeVss(can_vss_nbc_e type, const CANRxFrame& frame) {
	switch (type) {
		case BMW_e46:
			return processBMW_e46(frame);
		case BMW_e90:
			return processBMW_e90Vss(frame);
		case W202:
			return processW202(frame);
		case MK100_UHP:
			return processMk100UhpVss(frame);
		default:
			return unexpected;
	}
}

struct WssResult {
	float lf;
	float rf;
	float lr;
	float rr;
};

static int16_t E90WssRaw(const CANRxFrame& frame, int index) {
	return static_cast<int16_t>(frame.data8[index] | (frame.data8[index + 1] << 8));
}

static expected<WssResult> processBMW_e90Wss(const CANRxFrame& frame) {
	// E90 Wheel speed frame
	if (CAN_SID(frame) != 0x0ce) {
		return unexpected;
	}

	// WheelSpeed{FL,FR,RL,RR}, signed 16 bit, 0.0625 kph per LSB
	int16_t raw[4];
	for (int i = 0; i < 4; i++) {
		raw[i] = E90WssRaw(frame, 2 * i);

		// The DBC range is +-300kph, anything outside that (ie 0x8000) signals an invalid wheel
		if (raw[i] > 4800 || raw[i] < -4800) {
			return unexpected;
		}
	}

	return WssResult{raw[0] * 0.0625f, raw[1] * 0.0625f, raw[2] * 0.0625f, raw[3] * 0.0625f};
}

static constexpr float NcWss(uint16_t data) {
	return 0.01f * SWAP_UINT16(data) - 100;
}

static expected<WssResult> processMx5NcWss(const CANRxFrame& frame) {
	// NC ABS wheel speed frame
	if (CAN_SID(frame) != 0x4b0) {
		return unexpected;
	}

	return WssResult{NcWss(frame.data16[0]), NcWss(frame.data16[1]), NcWss(frame.data16[2]), NcWss(frame.data16[3])};
}

static expected<WssResult> processMk100UhpWss(const CANRxFrame& frame) {
	if (CAN_SID(frame) != UHP_01_CANID) {
		return unexpected;
	}

	// UHP_WhlVel_{FL,FR,RL,RR}, 12 bits each packed back to back from bit 0
	uint16_t lf = get12Bit_intel(frame, 0);
	uint16_t rf = get12Bit_intel(frame, 12);
	uint16_t lr = get12Bit_intel(frame, 24);
	uint16_t rr = get12Bit_intel(frame, 36);

	// There's no quality flag for the individual wheels, each one signals invalid in-band instead
	if (lf == 0xFFF || rf == 0xFFF || lr == 0xFFF || rr == 0xFFF) {
		return unexpected;
	}

	return WssResult{lf * UHP_SPEED_QUANT, rf * UHP_SPEED_QUANT, lr * UHP_SPEED_QUANT, rr * UHP_SPEED_QUANT};
}

static expected<WssResult> tryDecodeWss(can_vss_nbc_e type, const CANRxFrame& frame) {
	switch (type) {
		case BMW_e90:
			return processBMW_e90Wss(frame);
		case Mx5_NC:
			return processMx5NcWss(frame);
		case MK100_UHP:
			return processMk100UhpWss(frame);
		default:
			return unexpected;
	}
}

static expected<bool> processBMW_e90Brake(const CANRxFrame& frame) {
	// E90 MK60e5 brake status frame
	if (CAN_SID(frame) != 0x19E) {
		return unexpected;
	}

	// BrakeApplied, bits 46-47: the module's combined brake light switch + wheel pressure verdict
	//   0 = BLS off, pressures valid and none > 6 bar
	//   1 = BLS on, or any valid wheel pressure > 6 bar
	//   2 = BLS invalid
	//   3 = BLS off, but no wheel pressure valid
	// The separate BrakeSwitch signal (bits 40-41) is the raw BLS, so it can't help when this one
	// says the BLS is invalid.
	switch ((frame.data8[5] >> 6) & 0x03) {
		case 1:
			return true;
		case 0:
		case 3:
			// The switch is valid and off, which is all a hardwired brake switch would tell us
			return false;
		default:
			return unexpected;
	}
}

static expected<bool> processMk100UhpBrake(const CANRxFrame& frame) {
	// MK 100 UHP brake pressure/pedal frame
	if (CAN_SID(frame) != UHP_04_CANID) {
		return unexpected;
	}

	// bit 6: UHP_DrvBraking_Qf, set means the module can't tell whether the driver is braking
	if (frame.data8[0] & 0x40) {
		return unexpected;
	}

	// bit 0: UHP_DrvBraking
	return (frame.data8[0] & 0x01) != 0;
}

static expected<bool> tryDecodeBrake(can_vss_nbc_e type, const CANRxFrame& frame) {
	switch (type) {
		case BMW_e90:
			return processBMW_e90Brake(frame);
		case MK100_UHP:
			return processMk100UhpBrake(frame);
		default:
			return unexpected;
	}
}

static StoredValueSensor canSpeed(SensorType::VehicleSpeed, MS2NT(500));
// Wheel speeds track their rate of change for traction control
static constexpr efidur_t wheelRateInterval = MS2NT(50);
static RateSensor<StoredValueSensor> wssLf(wheelRateInterval, SensorType::WheelSpeedLF, MS2NT(500));
static RateSensor<StoredValueSensor> wssRf(wheelRateInterval, SensorType::WheelSpeedRF, MS2NT(500));
static RateSensor<StoredValueSensor> wssLr(wheelRateInterval, SensorType::WheelSpeedLR, MS2NT(500));
static RateSensor<StoredValueSensor> wssRr(wheelRateInterval, SensorType::WheelSpeedRR, MS2NT(500));

static bool brakeSwitchState = false;
static Timer brakeSwitchTimer;

expected<bool> getCanBrakePedalState() {
	// Same timeout as the speed sensors above
	if (brakeSwitchTimer.hasElapsedMs(500)) {
		return unexpected;
	}

	return brakeSwitchState;
}

void processCanRxVss(const CANRxFrame& frame, efitick_t nowNt) {
	if (!engineConfiguration->enableCanVss || !isInit) {
		return;
	}

	auto type = engineConfiguration->canVssNbcType;
	auto wssToVss = engineConfiguration->wssToVssMode;

	if (auto speed = tryDecodeVss(type, frame); speed && (wssToVss == WssToVssMode::None)) {
		canSpeed.setValidValue(speed.Value * engineConfiguration->canVssScaling, nowNt);
	}

	if (auto brake = tryDecodeBrake(type, frame)) {
		brakeSwitchState = brake.Value;
		brakeSwitchTimer.reset(nowNt);
	}

	if (auto wss = tryDecodeWss(type, frame)) {
		float lf = wss.Value.lf * engineConfiguration->canVssScaling;
		float rf = wss.Value.rf * engineConfiguration->canVssScaling;
		float lr = wss.Value.lr * engineConfiguration->canVssScaling;
		float rr = wss.Value.rr * engineConfiguration->canVssScaling;
		wssLf.setValidValue(lf, nowNt);
		wssRf.setValidValue(rf, nowNt);
		wssLr.setValidValue(lr, nowNt);
		wssRr.setValidValue(rr, nowNt);

		float frontAvg = (lf + rf) / 2;
		float rearAvg = (lr + rr) / 2;

		switch (wssToVss) {
			case WssToVssMode::AverageFront:
				canSpeed.setValidValue(frontAvg, nowNt);
				break;
			case WssToVssMode::AverageRear:
				canSpeed.setValidValue(rearAvg, nowNt);
				break;
			case WssToVssMode::AverageAll:
				canSpeed.setValidValue((frontAvg + rearAvg) / 2, nowNt);
				break;
			default:
				break;
		}
	}
}

// The DBC type is read for every frame, so changing it needs no restart
static bool isCanVssWanted() {
	return engineConfiguration->enableCanVss && engineConfiguration->canVssNbcType < CanVssLast;
}

void stopCanVss() {
	if (!isInit || isCanVssWanted()) {
		return;
	}

	canSpeed.unregister();
	wssLf.unregister();
	wssRf.unregister();
	wssLr.unregister();
	wssRr.unregister();

	isInit = false;
}

void startCanVss(bool /*isStartup*/) {
	if (!engineConfiguration->enableCanVss) {
		return;
	}

	if (!isCanVssWanted()) {
		firmwareError(
				ObdCode::OBD_Vehicle_Speed_SensorB, "Wrong Can DBC selected: %d", engineConfiguration->canVssNbcType);
		return;
	}

	if (isInit) {
		return;
	}

	canSpeed.Register();
	wssLf.Register();
	wssRf.Register();
	wssLr.Register();
	wssRr.Register();
	isInit = true;
}

void setCanVss(int type) {
	engineConfiguration->canVssNbcType = (can_vss_nbc_e)type;
}

#endif // EFI_CAN_SUPPORT
