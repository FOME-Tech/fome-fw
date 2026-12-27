/**
 * Vehicle and wheel speeds from CAN, received as frames on the primary bus.
 */

#include "pch.h"

#include "can.h"

static constexpr float VSS_KPH = 57;
// Front average 41, rear 45, all four 43
static constexpr float LF_KPH = 40;
static constexpr float RF_KPH = 42;
static constexpr float LR_KPH = 44;
static constexpr float RR_KPH = 46;

static void receive(uint32_t id, uint16_t a, uint16_t b = 0, uint16_t c = 0, uint16_t d = 0) {
	CANRxFrame frame = {};
	frame.SID = id;
	frame.DLC = 8;
	frame.data16[0] = a;
	frame.data16[1] = b;
	frame.data16[2] = c;
	frame.data16[3] = d;
	processCanRxMessage(CanBusIndex::Bus0, frame, getTimeNowNt());
}

// What a BMW E8x/E9x MK60e5 ABS module sends
static void receiveBmwSpeeds() {
	// Vehicle speed: bits 0-11, 0.1 kph per bit. Drive direction (bits 12-14) 0.
	receive(0x1A0, VSS_KPH * 10);
	// Wheel speeds: 0.0625 kph per bit
	receive(0x0CE, LF_KPH * 16, RF_KPH * 16, LR_KPH * 16, RR_KPH * 16);
}

static float vehicleSpeed() {
	return Sensor::getOrZero(SensorType::VehicleSpeed);
}

static void expectWheelSpeeds(float lf, float rf, float lr, float rr) {
	EXPECT_FLOAT_EQ(lf, Sensor::getOrZero(SensorType::WheelSpeedLF));
	EXPECT_FLOAT_EQ(rf, Sensor::getOrZero(SensorType::WheelSpeedRF));
	EXPECT_FLOAT_EQ(lr, Sensor::getOrZero(SensorType::WheelSpeedLR));
	EXPECT_FLOAT_EQ(rr, Sensor::getOrZero(SensorType::WheelSpeedRR));
}

class CanVss : public ::testing::Test {
protected:
	EngineTestHelper eth{engine_type_e::TEST_ENGINE};

	void SetUp() override {
		engineConfiguration->canVssNbcType = BMW_e90;
		engineConfiguration->canVssScaling = 1;
		engineConfiguration->wssToVssMode = WssToVssMode::None;
		setEnabled(false);
	}

	static void setEnabled(bool enabled) {
		engineConfiguration->enableCanVss = enabled;
		incrementGlobalConfigurationVersion();
	}
};

TEST_F(CanVss, StartsAndStopsByBurn) {
	receiveBmwSpeeds();
	EXPECT_FALSE(Sensor::hasSensor(SensorType::VehicleSpeed));

	for (int i = 0; i < 2; i++) {
		setEnabled(true);
		receiveBmwSpeeds();
		EXPECT_FLOAT_EQ(VSS_KPH, vehicleSpeed());
		expectWheelSpeeds(LF_KPH, RF_KPH, LR_KPH, RR_KPH);

		setEnabled(false);
		receiveBmwSpeeds();
		EXPECT_FALSE(Sensor::hasSensor(SensorType::VehicleSpeed));
		expectWheelSpeeds(0, 0, 0, 0);
	}
}

TEST_F(CanVss, WheelSpeedToVehicleSpeedModes) {
	setEnabled(true);

	const std::pair<WssToVssMode, float> modes[] = {
			{WssToVssMode::AverageFront, 41},
			{WssToVssMode::AverageRear, 45},
			{WssToVssMode::AverageAll, 43},
			{WssToVssMode::None, VSS_KPH},
	};

	for (auto [mode, expected] : modes) {
		engineConfiguration->wssToVssMode = mode;
		incrementGlobalConfigurationVersion();

		receiveBmwSpeeds();
		EXPECT_FLOAT_EQ(expected, vehicleSpeed());
	}
}

TEST_F(CanVss, ScalingAppliesToAllSpeeds) {
	engineConfiguration->canVssScaling = 1.5f;
	setEnabled(true);
	receiveBmwSpeeds();

	EXPECT_FLOAT_EQ(1.5f * VSS_KPH, vehicleSpeed());
	expectWheelSpeeds(1.5f * LF_KPH, 1.5f * RF_KPH, 1.5f * LR_KPH, 1.5f * RR_KPH);
}

TEST_F(CanVss, InvalidOnceFramesStop) {
	setEnabled(true);
	receiveBmwSpeeds();

	eth.moveTimeForwardMs(450);
	EXPECT_FLOAT_EQ(VSS_KPH, vehicleSpeed());
	expectWheelSpeeds(LF_KPH, RF_KPH, LR_KPH, RR_KPH);

	eth.moveTimeForwardMs(100);
	EXPECT_FALSE(Sensor::get(SensorType::VehicleSpeed).Valid);
	EXPECT_FALSE(Sensor::get(SensorType::WheelSpeedLF).Valid);
}

// The module's own markers for a signal it can't measure: the last good reading stays, until it times out
TEST_F(CanVss, BmwInvalidSignalsIgnored) {
	setEnabled(true);
	receiveBmwSpeeds();

	// Drive direction 7
	receive(0x1A0, 0x7000 | 100);
	// Past the range the module sends
	receive(0x1A0, 0xFFF);
	// One wheel invalid
	receive(0x0CE, 100 * 16, 0x8000, 100 * 16, 100 * 16);

	EXPECT_FLOAT_EQ(VSS_KPH, vehicleSpeed());
	expectWheelSpeeds(LF_KPH, RF_KPH, LR_KPH, RR_KPH);
}

// The wired and CAN speed sensors both register as vehicle speed: one burn hands it from one to the other, with the
// engine running
TEST_F(CanVss, HandoverWithWiredInOneBurn) {
	engineConfiguration->vehicleSpeedSensorInputPin = Gpio::A0;
	incrementGlobalConfigurationVersion();
	auto wired = Sensor::getSensorOfType(SensorType::VehicleSpeed);
	ASSERT_NE(nullptr, wired);

	engine->rpmCalculator.setRpmValue(1000);

	for (int i = 0; i < 2; i++) {
		engineConfiguration->vehicleSpeedSensorInputPin = Gpio::Unassigned;
		setEnabled(true);
		EXPECT_NE(wired, Sensor::getSensorOfType(SensorType::VehicleSpeed));
		receiveBmwSpeeds();
		EXPECT_FLOAT_EQ(VSS_KPH, vehicleSpeed());

		engineConfiguration->vehicleSpeedSensorInputPin = Gpio::A0;
		setEnabled(false);
		EXPECT_EQ(wired, Sensor::getSensorOfType(SensorType::VehicleSpeed));
		// It has no reading yet, and mustn't show the CAN one
		receiveBmwSpeeds();
		EXPECT_NE(VSS_KPH, vehicleSpeed());
	}
}
