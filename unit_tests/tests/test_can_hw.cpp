/**
 * CAN buses following the configuration, on the fake driver in chibios-mock/mock_can.h: CAND1 is on D0/D1, and CAND2 on
 * B12/B13.
 */

#include "pch.h"

#include "can_hw.h"
#include "can_msg_tx.h"
#include "config_steps.h"
#include "pin_repository.h"

static void assignBothBuses(engine_configuration_s* cfg) {
	cfg->canRxPin = Gpio::D0;
	cfg->canTxPin = Gpio::D1;
	cfg->can2RxPin = Gpio::B12;
	cfg->can2TxPin = Gpio::B13;
	cfg->canBaudRate = B500KBPS;
	cfg->can2BaudRate = B500KBPS;
	cfg->canReadEnabled = true;
	cfg->canWriteEnabled = true;
}

static const char* pinOwner(Gpio pin) {
	return getBrainUsedPin(brainPin_to_index(pin));
}

static void send(uint32_t id, CanBusIndex bus) {
	CanTxMessage msg(id, 8, bus);
}

class CanHw : public ::testing::Test {
protected:
	EngineTestHelper eth{engine_type_e::TEST_ENGINE, assignBothBuses};

	void TearDown() override {
		CAND1.txFull = false;
		CAND2.txFull = false;
	}
};

TEST_F(CanHw, StartsAtBoot) {
	EXPECT_TRUE(getIsCanEnabled());

	EXPECT_EQ(CAN_READY, CAND1.state);
	EXPECT_EQ(findCanConfig(B500KBPS), CAND1.config);
	EXPECT_EQ(CAN_READY, CAND2.state);
	EXPECT_EQ(findCanConfig(B500KBPS), CAND2.config);

	for (auto pin : {Gpio::D0, Gpio::D1, Gpio::B12, Gpio::B13}) {
		EXPECT_NE(nullptr, pinOwner(pin));
	}

	send(0x123, CanBusIndex::Bus0);
	send(0x456, CanBusIndex::Bus1);
	ASSERT_EQ(1u, CAND1.sent.size());
	EXPECT_EQ(0x123u, CAND1.sent[0].SID);
	ASSERT_EQ(1u, CAND2.sent.size());
	EXPECT_EQ(0x456u, CAND2.sent[0].SID);
}

TEST_F(CanHw, BitrateChangeRestartsOnlyThatBus) {
	int starts1 = CAND1.startCount;
	int starts2 = CAND2.startCount;

	engineConfiguration->can2BaudRate = B250KBPS;
	incrementGlobalConfigurationVersion();

	EXPECT_EQ(starts1, CAND1.startCount);
	EXPECT_EQ(findCanConfig(B500KBPS), CAND1.config);
	EXPECT_EQ(starts2 + 1, CAND2.startCount);
	EXPECT_EQ(findCanConfig(B250KBPS), CAND2.config);

	send(0x456, CanBusIndex::Bus1);
	EXPECT_EQ(1u, CAND2.sent.size());
}

TEST_F(CanHw, UnrelatedBurnRestartsNothing) {
	int starts1 = CAND1.startCount;
	int starts2 = CAND2.startCount;

	engineConfiguration->rpmHardLimit++;
	incrementGlobalConfigurationVersion();

	EXPECT_EQ(starts1, CAND1.startCount);
	EXPECT_EQ(starts2, CAND2.startCount);
}

TEST_F(CanHw, StopsWhenNothingIsEnabled) {
	// Either one keeps the buses running
	engineConfiguration->canReadEnabled = false;
	incrementGlobalConfigurationVersion();
	EXPECT_EQ(CAN_READY, CAND1.state);

	engineConfiguration->canWriteEnabled = false;
	incrementGlobalConfigurationVersion();
	EXPECT_FALSE(getIsCanEnabled());
	EXPECT_EQ(CAN_STOP, CAND1.state);
	EXPECT_EQ(CAN_STOP, CAND2.state);
	for (auto pin : {Gpio::D0, Gpio::D1, Gpio::B12, Gpio::B13}) {
		EXPECT_EQ(nullptr, pinOwner(pin));
	}

	engineConfiguration->canReadEnabled = true;
	incrementGlobalConfigurationVersion();
	EXPECT_EQ(CAN_READY, CAND1.state);
	EXPECT_EQ(CAN_READY, CAND2.state);
}

TEST_F(CanHw, PrimaryBusRemoved) {
	engineConfiguration->canRxPin = Gpio::Unassigned;
	engineConfiguration->canTxPin = Gpio::Unassigned;
	incrementGlobalConfigurationVersion();

	EXPECT_EQ(CAN_STOP, CAND1.state);
	EXPECT_EQ(nullptr, pinOwner(Gpio::D1));

	// The secondary bus doesn't need the primary one
	EXPECT_TRUE(getIsCanEnabled());
	EXPECT_EQ(CAN_READY, CAND2.state);
	EXPECT_NE(nullptr, pinOwner(Gpio::B13));

	// Now sending on the primary bus is a configuration problem
	int warnings = eth.getWarningCounter();
	send(0x123, CanBusIndex::Bus0);
	EXPECT_EQ(warnings + 1, eth.getWarningCounter());
}

TEST_F(CanHw, BusesSwapPinsInOneBurn) {
	std::swap(engineConfiguration->canRxPin, engineConfiguration->can2RxPin);
	std::swap(engineConfiguration->canTxPin, engineConfiguration->can2TxPin);
	incrementGlobalConfigurationVersion();

	send(0x123, CanBusIndex::Bus0);
	send(0x456, CanBusIndex::Bus1);
	ASSERT_EQ(1u, CAND2.sent.size());
	EXPECT_EQ(0x123u, CAND2.sent[0].SID);
	ASSERT_EQ(1u, CAND1.sent.size());
	EXPECT_EQ(0x456u, CAND1.sent[0].SID);
}

// While a burn has the bus stopped, frames are dropped: sending on a stopped driver would halt the ECU, and it isn't a
// configuration problem to warn about
TEST_F(CanHw, FramesDroppedDuringRestart) {
	int warnings = eth.getWarningCounter();

	engineConfiguration->canBaudRate = B250KBPS;
	configStepsBeginChange();
	ASSERT_EQ(CAN_STOP, CAND1.state);
	send(0x123, CanBusIndex::Bus0);
	configStepsFinishChange();

	EXPECT_EQ(0u, CAND1.sent.size());
	EXPECT_EQ(warnings, eth.getWarningCounter());

	send(0x123, CanBusIndex::Bus0);
	EXPECT_EQ(1u, CAND1.sent.size());
}

// Nobody else on the bus, or at another bitrate: the driver's queue stays full
TEST_F(CanHw, FramesThatCannotBeSentAreCounted) {
	CAND1.txFull = true;
	auto notOk = engine->outputChannels.canWriteNotOk;

	send(0x123, CanBusIndex::Bus0);

	EXPECT_EQ(notOk + 1, engine->outputChannels.canWriteNotOk);
}

TEST(CanHwErrors, BothBusesOnTheSamePins) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, assignBothBuses);

	engineConfiguration->can2RxPin = engineConfiguration->canRxPin;
	engineConfiguration->can2TxPin = engineConfiguration->canTxPin;
	EXPECT_FATAL_ERROR(incrementGlobalConfigurationVersion());
}

// The wired and CAN speed sensors both register as vehicle speed: one burn hands it from one to the other
TEST(CanVss, HandoverFromWiredInOneBurn) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, assignBothBuses);

	engineConfiguration->canVssNbcType = BMW_e90;
	engineConfiguration->canVssScaling = 1;

	engineConfiguration->vehicleSpeedSensorInputPin = Gpio::A0;
	incrementGlobalConfigurationVersion();
	auto wired = Sensor::getSensorOfType(SensorType::VehicleSpeed);
	ASSERT_NE(nullptr, wired);

	for (int i = 0; i < 2; i++) {
		engineConfiguration->vehicleSpeedSensorInputPin = Gpio::Unassigned;
		engineConfiguration->enableCanVss = true;
		incrementGlobalConfigurationVersion();
		auto can = Sensor::getSensorOfType(SensorType::VehicleSpeed);
		EXPECT_NE(nullptr, can);
		EXPECT_NE(wired, can);

		// 57 kph, 0.1 kph per bit
		CANRxFrame frame = {};
		frame.SID = 0x1A0;
		frame.DLC = 8;
		frame.data16[0] = 570;
		processCanRxMessage(CanBusIndex::Bus0, frame, getTimeNowNt());
		EXPECT_FLOAT_EQ(57, Sensor::getOrZero(SensorType::VehicleSpeed));

		engineConfiguration->vehicleSpeedSensorInputPin = Gpio::A0;
		engineConfiguration->enableCanVss = false;
		incrementGlobalConfigurationVersion();
		EXPECT_EQ(wired, Sensor::getSensorOfType(SensorType::VehicleSpeed));
	}
}
