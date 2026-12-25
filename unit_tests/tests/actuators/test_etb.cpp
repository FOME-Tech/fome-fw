/*
 * @file test_etb.cpp
 *
 * @date Dec 13, 2019
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#include "electronic_throttle_impl.h"
#include "dc_motor.h"
#include "idle_thread.h"
#include "malfunction_central.h"

#include "mocks.h"

using ::testing::_;
using ::testing::Ne;
using ::testing::Return;
using ::testing::StrictMock;

class MockTorqueModel : public TorqueModelBase {
public:
	MOCK_METHOD(float, driverDemand, (), (const, override));
	MOCK_METHOD(percent_t, getThrottleRequest, (), (override));

	// Unused by the ETB tests, but required to make the class concrete.
	expected<float> idleDemand(float /*driverDemand*/) override {
		return 0;
	}
	float getTorqueLoss() override {
		return 0;
	}
	float applyTorqueLimits(float torqueRequested) override {
		return torqueRequested;
	}
	void commandAirmass(float, float) override {}
	void commandSparkReduction(float) override {}
};

TEST(etb, initializationNoPedal) {
	StrictMock<MockEtb> mocks[ETB_COUNT];

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	for (int i = 0; i < ETB_COUNT; i++) {
		engine->etbControllers[i] = &mocks[i];
	}

	EXPECT_CALL(mocks[0], init(DC_Throttle1, _, _, _, false)).WillOnce(Return(false));
	EXPECT_CALL(mocks[1], init(DC_Throttle2, _, _, _, false)).WillOnce(Return(false));

	// This shouldn't throw, since no throttles are configured, but no pedal is configured either
	EXPECT_NO_FATAL_ERROR(doInitElectronicThrottle());
}

TEST(etb, initializationMissingThrottle) {
	StrictMock<MockEtb> mocks[ETB_COUNT];

	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) {
		engineConfiguration->etbFunctions[0] = DC_None;
		engineConfiguration->etbFunctions[1] = DC_None;
	});

	for (int i = 0; i < ETB_COUNT; i++) {
		engine->etbControllers[i] = &mocks[i];
	}

	// Each still hears that it's unassigned, so one unassigned by a burn stops (no motor hardware touched)
	EXPECT_CALL(mocks[0], init(DC_None, nullptr, nullptr, _, true)).WillOnce(Return(false));
	EXPECT_CALL(mocks[1], init(DC_None, nullptr, nullptr, _, true)).WillOnce(Return(false));

	// Must have a sensor configured before init
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0, true);
	Sensor::setMockValue(SensorType::AcceleratorPedalPrimary, 0);

	// This should throw: a pedal is configured but no throttles
	EXPECT_FATAL_ERROR(doInitElectronicThrottle());
}

TEST(etb, initializationSingleThrottle) {
	StrictMock<MockEtb> mocks[ETB_COUNT];

	EXPECT_CALL(mocks[0], isEtbMode()).WillOnce(Return(true));

	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) {
		engineConfiguration->etbFunctions[0] = DC_Throttle1;
		engineConfiguration->etbFunctions[1] = DC_None;
	});

	for (int i = 0; i < ETB_COUNT; i++) {
		engine->etbControllers[i] = &mocks[i];
	}

	// Must have a sensor configured before init
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0, true);
	Sensor::setMockValue(SensorType::AcceleratorPedalPrimary, 0);

	// Expect mock0 to be init as throttle 1, and PID params
	EXPECT_CALL(mocks[0], init(DC_Throttle1, _, &engineConfiguration->etb, Ne(nullptr), true)).WillOnce(Return(true));

	// Expect mock1 to be init as none
	EXPECT_CALL(mocks[1], init(DC_None, nullptr, nullptr, _, true)).WillOnce(Return(false));

	doInitElectronicThrottle();
}

TEST(etb, initializationSingleThrottleInSecondSlot) {
	StrictMock<MockEtb> mocks[ETB_COUNT];

	EXPECT_CALL(mocks[1], isEtbMode()).WillOnce(Return(true));

	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) {
		engineConfiguration->etbFunctions[0] = DC_None;
		engineConfiguration->etbFunctions[1] = DC_Throttle1;
	});

	for (int i = 0; i < ETB_COUNT; i++) {
		engine->etbControllers[i] = &mocks[i];
	}

	// Must have a sensor configured before init
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0, true);
	Sensor::setMockValue(SensorType::AcceleratorPedalPrimary, 0, false);

	// Expect mock0 to be init as none
	EXPECT_CALL(mocks[0], init(DC_None, nullptr, nullptr, _, true)).WillOnce(Return(false));

	// Expect mock1 to be init as throttle 1, and PID params
	EXPECT_CALL(mocks[1], init(DC_Throttle1, _, &engineConfiguration->etb, Ne(nullptr), true)).WillOnce(Return(true));

	doInitElectronicThrottle();
}

TEST(etb, initializationDualThrottle) {
	StrictMock<MockEtb> mocks[ETB_COUNT];

	EXPECT_CALL(mocks[0], isEtbMode()).WillOnce(Return(true));
	EXPECT_CALL(mocks[1], isEtbMode()).WillOnce(Return(true));

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	for (int i = 0; i < ETB_COUNT; i++) {
		engine->etbControllers[i] = &mocks[i];
	}

	// Must have a sensor configured before init
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0, true);
	Sensor::setMockValue(SensorType::AcceleratorPedalPrimary, 0, false);

	Sensor::setMockValue(SensorType::Tps1, 25.0f, true);
	Sensor::setMockValue(SensorType::Tps2, 25.0f, true);

	engineConfiguration->etbFunctions[0] = DC_Throttle1;
	engineConfiguration->etbFunctions[1] = DC_Throttle2;

	// Expect mock0 to be init as throttle 1, and PID params
	EXPECT_CALL(mocks[0], init(DC_Throttle1, _, &engineConfiguration->etb, Ne(nullptr), true)).WillOnce(Return(true));

	// Expect mock1 to be init as throttle 2, and PID params
	EXPECT_CALL(mocks[1], init(DC_Throttle2, _, &engineConfiguration->etb, Ne(nullptr), true)).WillOnce(Return(true));

	doInitElectronicThrottle();
}

TEST(etb, initializationWastegate) {
	StrictMock<MockEtb> mocks[ETB_COUNT];

	EXPECT_CALL(mocks[0], isEtbMode()).WillOnce(Return(false));

	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) {
		engineConfiguration->etbFunctions[0] = DC_Wastegate;
		engineConfiguration->etbFunctions[1] = DC_None;
	});

	for (int i = 0; i < ETB_COUNT; i++) {
		engine->etbControllers[i] = &mocks[i];
	}

	// Expect mock0 to be init as throttle 1, and PID wastegate params
	EXPECT_CALL(mocks[0], init(DC_Wastegate, _, &engineConfiguration->etbWastegatePid, Ne(nullptr), false))
			.WillOnce(Return(true));

	// Expect mock1 to be init as none
	EXPECT_CALL(mocks[1], init(DC_None, nullptr, nullptr, _, false)).WillOnce(Return(false));

	doInitElectronicThrottle();
}

TEST(etb, initializationNoFunction) {
	StrictMock<MockMotor> motor;

	EtbController dut;

	// When init called with DC_None, should ignore the provided params and return false
	EXPECT_FALSE(dut.init(DC_None, &motor, nullptr, nullptr, false));

	// This should no-op, it shouldn't call motor.set(float duty)
	dut.setOutput(0.5f);
}

// A burn that unassigns a running DC motor function stops driving its motor
TEST(etb, unassignedByBurnReleasesMotor) {
	StrictMock<MockMotor> motor;

	EtbController dut;
	pid_s pid = {};

	// A wastegate needs no pedal or redundant sensors
	EXPECT_TRUE(dut.init(DC_Wastegate, &motor, &pid, nullptr, false));

	EXPECT_CALL(motor, disable(_));
	EXPECT_FALSE(dut.init(DC_None, nullptr, nullptr, nullptr, false));

	// No more output to the motor: the strict mock fails on any call
	dut.setOutput(0.5f);
}

TEST(etb, initializationNotRedundantTps) {
	EtbController dut;

	// Needs pedal for init
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	// Not redundant, should fail upon init
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, false);

	EXPECT_FATAL_ERROR(dut.init(DC_Throttle1, nullptr, nullptr, nullptr, true));
}

TEST(etb, initializationNotRedundantPedal) {
	EtbController dut;

	// Init pedal without redundancy
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, false);

	// Normal redundant TPS
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);

	EXPECT_FATAL_ERROR(dut.init(DC_Throttle1, nullptr, nullptr, nullptr, true));
}

TEST(etb, initializationNoPrimarySensor) {
	Sensor::resetAllMocks();

	EtbController dut;

	// Needs pedal for init
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	// Redundant, but no primary configured
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);

	EXPECT_FALSE(dut.init(DC_Throttle1, nullptr, nullptr, nullptr, true));

	// Now configure primary TPS
	Sensor::setMockValue(SensorType::Tps1Primary, 0);

	// With primary TPS, should return true (ie, throttle was configured)
	EXPECT_TRUE(dut.init(DC_Throttle1, nullptr, nullptr, nullptr, true));
}

TEST(etb, initializationNoThrottles) {
	// This tests the case where you don't want an ETB, and expect everything to go fine
	EtbController duts[2];

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	for (int i = 0; i < ETB_COUNT; i++) {
		engine->etbControllers[i] = &duts[i];
	}

	// Configure ETB functions, but no pedal
	engineConfiguration->etbFunctions[0] = DC_Throttle1;
	engineConfiguration->etbFunctions[1] = DC_Throttle2;

	// No pedal - don't init ETBs
	Sensor::resetMockValue(SensorType::AcceleratorPedal);

	// Not redundant TPS (aka cable throttle)
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, false);

	EXPECT_NO_FATAL_ERROR(initElectronicThrottle());
}

TEST(etb, idlePlumbing) {
	StrictMock<MockEtb> mocks[ETB_COUNT];

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	Sensor::setMockValue(SensorType::AcceleratorPedal, 50.0f, true);

	for (int i = 0; i < ETB_COUNT; i++) {
		engine->etbControllers[i] = &mocks[i];

		EXPECT_CALL(mocks[i], setIdlePosition(33.0f));
	}

	applyIACposition(33.0f);
}

TEST(etb, testSetpointOnlyPedal) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	EtbController etb;

	// Mock pedal map that's just passthru pedal -> target
	StrictMock<MockVp3d> pedalMap;
	EXPECT_CALL(pedalMap, getValue(_, _)).WillRepeatedly([](float xRpm, float y) { return y; });

	// Uninitialized ETB must return unexpected (and not deference a null pointer)
	EXPECT_EQ(etb.getSetpoint(), unexpected);

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	etb.init(DC_Throttle1, nullptr, nullptr, &pedalMap, true);

	// Check endpoints and midpoint
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);
	EXPECT_EQ(1, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 50.0f, true);
	EXPECT_EQ(50, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 100.0f, true);
	EXPECT_EQ(99, etb.getSetpoint().value_or(-1));

	// Test some floating point pedal/output values
	Sensor::setMockValue(SensorType::AcceleratorPedal, 50.8302f, true);
	EXPECT_NEAR(50.8302, etb.getSetpoint().value_or(-1), EPS4D);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 51.6605f, true);
	EXPECT_NEAR(51.6605, etb.getSetpoint().value_or(-1), EPS4D);

	// Valid but out of range - should clamp to [0, 100]
	Sensor::setMockValue(SensorType::AcceleratorPedal, -5, true);
	EXPECT_EQ(1, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 105, true);
	EXPECT_EQ(99, etb.getSetpoint().value_or(-1));

	// Test invalid pedal position - should give 0 position
	Sensor::resetMockValue(SensorType::AcceleratorPedal);
	EXPECT_EQ(1, etb.getSetpoint().value_or(-1));

	// Check that adjustable clamping works correctly
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0, true);
	EXPECT_EQ(1, etb.getSetpoint().value_or(-1));

	engineConfiguration->etbMaximumPosition = 90;
	Sensor::setMockValue(SensorType::AcceleratorPedal, 85, true);
	EXPECT_EQ(85, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 90, true);
	EXPECT_EQ(90, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 95, true);
	EXPECT_EQ(90, etb.getSetpoint().value_or(-1));
}

TEST(etb, setpointSecondThrottleTrim) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// Mock pedal map that's just passthru pedal -> target
	StrictMock<MockVp3d> pedalMap;
	EXPECT_CALL(pedalMap, getValue(_, _)).WillRepeatedly([](float xRpm, float y) { return y; });

	struct MockEtb2 : EtbController2 {
		MOCK_METHOD(percent_t, getThrottleTrim, (float rpm, percent_t targetPosition), (const, override));
	};

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	StrictMock<MockEtb2> etb;
	etb.init(DC_Throttle1, nullptr, nullptr, &pedalMap, true);
	// Should get called with the un-adjusted setpoint
	EXPECT_CALL(etb, getThrottleTrim(0, 47)).WillOnce(Return(4));

	Sensor::setMockValue(SensorType::AcceleratorPedal, 47, true);
	EXPECT_EQ(51, etb.getSetpoint().value_or(-1));
}

TEST(etb, setpointIdle) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// Use ETB for idle, but don't give it any range (yet)
	engineConfiguration->etbIdleThrottleRange = 0;

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	EtbController etb;

	// Mock pedal map that's just passthru pedal -> target
	StrictMock<MockVp3d> pedalMap;
	EXPECT_CALL(pedalMap, getValue(_, _)).WillRepeatedly([](float xRpm, float y) { return y; });
	etb.init(DC_Throttle1, nullptr, nullptr, &pedalMap, true);

	// No idle range, should just pass pedal
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);
	EXPECT_EQ(1, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 50.0f, true);
	EXPECT_EQ(50, etb.getSetpoint().value_or(-1));

	// Idle should now have 10% range
	engineConfiguration->etbIdleThrottleRange = 10;

	// 50% idle position should increase setpoint by 5% when closed, and 0% when open
	etb.setIdlePosition(50);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);
	EXPECT_FLOAT_EQ(5, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 50.0f, true);
	EXPECT_FLOAT_EQ(52.5, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 100.0f, true);
	EXPECT_FLOAT_EQ(99, etb.getSetpoint().value_or(-1));

	// 100% setpoint should increase by 10% closed, scaled 0% at wot
	etb.setIdlePosition(100);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);
	EXPECT_FLOAT_EQ(10, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 50.0f, true);
	EXPECT_FLOAT_EQ(55, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 100.0f, true);
	EXPECT_FLOAT_EQ(99, etb.getSetpoint().value_or(-1));

	// 125% setpoint should clamp to 10% increase
	etb.setIdlePosition(125);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);
	EXPECT_FLOAT_EQ(10, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 50.0f, true);
	EXPECT_FLOAT_EQ(55, etb.getSetpoint().value_or(-1));
}

TEST(etb, setpointRevLimit) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// Configure 5000 limit start, with 750 rpm taper
	engineConfiguration->etbRevLimitStart = 5000;
	engineConfiguration->etbRevLimitRange = 750;

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	EtbController etb;

	// Mock pedal map to just return 80%
	StrictMock<MockVp3d> pedalMap;
	EXPECT_CALL(pedalMap, getValue(_, _)).WillRepeatedly([](float, float) { return 80; });
	etb.init(DC_Throttle1, nullptr, nullptr, &pedalMap, true);

	// Below threshold, should return unadjusted throttle
	Sensor::setMockValue(SensorType::Rpm, 1000);
	EXPECT_NEAR(80, etb.getSetpoint().value_or(-1), 1e-4);

	// At threshold, should return unadjusted throttle
	Sensor::setMockValue(SensorType::Rpm, 5000);
	EXPECT_NEAR(80, etb.getSetpoint().value_or(-1), 1e-4);

	// Middle of range, should return half of unadjusted
	Sensor::setMockValue(SensorType::Rpm, 5375);
	EXPECT_NEAR(40, etb.getSetpoint().value_or(-1), 1e-4);

	// At limit+range, should return 0
	Sensor::setMockValue(SensorType::Rpm, 5750);
	EXPECT_NEAR(1, etb.getSetpoint().value_or(-1), 1e-4);

	// Above limit+range, should return 0
	Sensor::setMockValue(SensorType::Rpm, 6000);
	EXPECT_NEAR(1, etb.getSetpoint().value_or(-1), 1e-4);
}

TEST(etb, setpointNoPedalMap) {
	EtbController etb;

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	// Don't pass a pedal map
	etb.init(DC_Throttle1, nullptr, nullptr, nullptr, true);

	EXPECT_EQ(etb.getSetpoint(), unexpected);
}

TEST(etb, setpointWastegateController) {
	EtbController etb;

	etb.init(DC_Wastegate, nullptr, nullptr, nullptr, false);

	etb.setWastegatePosition(0);
	EXPECT_FLOAT_EQ(0, etb.getSetpoint().value_or(-1));
	etb.setWastegatePosition(50);
	EXPECT_FLOAT_EQ(50, etb.getSetpoint().value_or(-1));
	etb.setWastegatePosition(100);
	EXPECT_FLOAT_EQ(100, etb.getSetpoint().value_or(-1));

	// Out of range should be clamped
	etb.setWastegatePosition(-10);
	EXPECT_FLOAT_EQ(0, etb.getSetpoint().value_or(-1));
	etb.setWastegatePosition(110);
	EXPECT_FLOAT_EQ(100, etb.getSetpoint().value_or(-1));
}

TEST(etb, setpointLuaAdder) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	EtbController etb;

	// Mock pedal map to just return 50%
	StrictMock<MockVp3d> pedalMap;
	EXPECT_CALL(pedalMap, getValue(_, _)).WillRepeatedly([](float, float) { return 50; });
	etb.init(DC_Throttle1, nullptr, nullptr, &pedalMap, true);

	// No adjustment, should be unadjusted
	etb.setLuaAdjustment(0);
	EXPECT_EQ(50, etb.getSetpoint().value_or(-1));

	// Normal adjustments should do as expected
	etb.setLuaAdjustment(10);
	EXPECT_EQ(60, etb.getSetpoint().value_or(-1));
	etb.setLuaAdjustment(-10);
	EXPECT_EQ(40, etb.getSetpoint().value_or(-1));

	// Crazy adjustments don't cause unreasonable target
	etb.setLuaAdjustment(1000);
	EXPECT_EQ(99, etb.getSetpoint().value_or(-1));
	etb.setLuaAdjustment(-1000);
	EXPECT_EQ(1, etb.getSetpoint().value_or(-1));

	int startTime = 1e6;
	setTimeNowUs(startTime);

	// Adjustment works immediately after setting
	etb.setLuaAdjustment(10);
	EXPECT_EQ(60, etb.getSetpoint().value_or(-1));

	// Adjustment works 0.19 second after setting
	setTimeNowUs(startTime + 0.19 * 1e6);
	EXPECT_EQ(60, etb.getSetpoint().value_or(-1));

	// Adjustment resets to 0 after 0.21 second
	setTimeNowUs(startTime + 0.21 * 1e6);
	EXPECT_EQ(50, etb.getSetpoint().value_or(-1));
}

TEST(etb, etbTpsSensor) {
	// Throw some distinct values on the TPS sensors so we can identify that we're getting the correct one
	Sensor::setMockValue(SensorType::Tps1, 25.0f, true);
	Sensor::setMockValue(SensorType::Tps2, 75.0f, true);
	Sensor::setMockValue(SensorType::WastegatePosition, 33.0f);

	// Redundant accelerator pedal required for init
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0, true);

	// Test first throttle
	{
		EtbController etb;
		etb.init(DC_Throttle1, nullptr, nullptr, nullptr, true);
		EXPECT_EQ(etb.observePlant().Value, 25.0f);
	}

	// Test second throttle
	{
		EtbController etb;
		etb.init(DC_Throttle2, nullptr, nullptr, nullptr, true);
		EXPECT_EQ(etb.observePlant().Value, 75.0f);
	}

	// Test wastegate control
	{
		EtbController etb;
		etb.init(DC_Wastegate, nullptr, nullptr, nullptr, true);
		EXPECT_EQ(etb.observePlant().Value, 33.0f);
	}
}

class EtbOutput : public ::testing::TestWithParam<dc_function_e> {
protected:
	EngineTestHelper eth{engine_type_e::TEST_ENGINE};
	StrictMock<MockMotor> motor;
	EtbController controller;

	void SetUp() override {
		Sensor::setMockValue(SensorType::Tps1Primary, 0);
		Sensor::setMockValue(SensorType::Tps2Primary, 0);
		Sensor::setMockValue(SensorType::Tps1, 0, true);
		Sensor::setMockValue(SensorType::Tps2, 0, true);
		Sensor::setMockValue(SensorType::AcceleratorPedal, 0, true);
		ASSERT_TRUE(controller.init(GetParam(), &motor, nullptr, nullptr, true));
	}
};

TEST_P(EtbOutput, invalidDisablesPreviouslyActiveMotor) {
	::testing::InSequence sequence;
	EXPECT_CALL(motor, enable());
	EXPECT_CALL(motor, set(0.25f));
	EXPECT_CALL(motor, disable(_)).Times(2);

	controller.setOutput(25.0f);
	EXPECT_FLOAT_EQ(25, controller.m_outputDuty);
	controller.setOutput(unexpected);
	EXPECT_FLOAT_EQ(0, controller.m_outputDuty);
	controller.setOutput(UnexpectedCode::Timeout);
	EXPECT_FLOAT_EQ(0, controller.m_outputDuty);
}

TEST_P(EtbOutput, validOutputPreservesDirectionAndLimits) {
	::testing::InSequence sequence;
	const float outputs[] = {-110, -25, 0, 25, 110};
	const float duties[] = {-0.9f, -0.25f, 0, 0.25f, 0.9f};
	for (size_t i = 0; i < efi::size(outputs); i++) {
		EXPECT_CALL(motor, enable());
		EXPECT_CALL(motor, set(duties[i]));
		controller.setOutput(outputs[i]);
	}
}

TEST_P(EtbOutput, pauseAppliesOnlyToThrottles) {
	engineConfiguration->pauseEtbControl = true;
	if (GetParam() == DC_Wastegate) {
		EXPECT_CALL(motor, enable());
		EXPECT_CALL(motor, set(0.25f));
	} else {
		EXPECT_CALL(motor, disable(_));
	}
	controller.setOutput(25.0f);
}

TEST_P(EtbOutput, throttleLimpDoesNotInhibitWastegate) {
	getLimpManager()->fatalError();
	if (GetParam() == DC_Wastegate) {
		EXPECT_CALL(motor, enable());
		EXPECT_CALL(motor, set(0.25f));
	} else {
		EXPECT_CALL(motor, disable(_));
	}
	controller.setOutput(25.0f);
}

TEST_P(EtbOutput, limpOverrideDoesNotAllowInvalidOutput) {
	getLimpManager()->fatalError();
	engine->etbIgnoreJamProtection = true;
	EXPECT_CALL(motor, disable(_));
	controller.setOutput(unexpected);
}

TEST_P(EtbOutput, nonFiniteDisablesMotor) {
	EXPECT_CALL(motor, disable(_)).Times(3);
	controller.setOutput(NAN);
	controller.setOutput(INFINITY);
	controller.setOutput(-INFINITY);
	EXPECT_FLOAT_EQ(0, controller.m_outputDuty);
}

INSTANTIATE_TEST_SUITE_P(ActuatorModes, EtbOutput, ::testing::Values(DC_Throttle1, DC_Throttle2, DC_Wastegate));

TEST(etb, wastegateFeedbackLossAndRecovery) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	StrictMock<MockMotor> motor;
	pid_s pid = {};
	pid.pFactor = 1;
	pid.minValue = -100;
	pid.maxValue = 100;
	EtbController controller;
	ASSERT_TRUE(controller.init(DC_Wastegate, &motor, &pid, nullptr, false));
	controller.setWastegatePosition(50);

	::testing::InSequence sequence;
	// A missing sensor must keep the bridge disabled even before the first valid sample.
	EXPECT_CALL(motor, disable(_));
	Sensor::setInvalidMockValue(SensorType::WastegatePosition);
	controller.update();
	EXPECT_FLOAT_EQ(0, controller.m_outputDuty);

	EXPECT_CALL(motor, enable());
	EXPECT_CALL(motor, set(0.25f));
	Sensor::setMockValue(SensorType::WastegatePosition, 25);
	controller.update();
	EXPECT_FLOAT_EQ(25, controller.m_outputDuty);

	// Losing feedback must stop the active motor and keep it disabled on subsequent updates.
	EXPECT_CALL(motor, disable(_)).Times(2);
	Sensor::setInvalidMockValue(SensorType::WastegatePosition);
	controller.update();
	controller.update();
	EXPECT_FLOAT_EQ(0, controller.m_outputDuty);

	// Valid feedback restores closed-loop control, including the opposite direction.
	EXPECT_CALL(motor, enable());
	EXPECT_CALL(motor, set(-0.25f));
	Sensor::setMockValue(SensorType::WastegatePosition, 75);
	controller.update();
	EXPECT_FLOAT_EQ(-25, controller.m_outputDuty);
}

// One NaN getting in to the controller must not stick in the PID after the inputs are good again
TEST(etb, recoversFromNanInput) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	StrictMock<MockMotor> motor;
	StrictMock<MockVp3d> pedalMap;
	EXPECT_CALL(pedalMap, getValue(_, _)).WillRepeatedly(Return(50));

	engineConfiguration->disableEtbWhenEngineStopped = false;
	setArrayValues(config->etbBiasValues, 0);

	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 40, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 50, true);

	pid_s pid = {};
	pid.pFactor = 1;
	pid.iFactor = 1;
	pid.minValue = -100;
	pid.maxValue = 100;

	EtbController etb;
	ASSERT_TRUE(etb.init(DC_Throttle1, &motor, &pid, &pedalMap, true));

	::testing::InSequence sequence;

	// 10% error: P gives 10% duty, plus a little from I
	EXPECT_CALL(motor, enable());
	EXPECT_CALL(motor, set(::testing::FloatNear(0.1f, 0.001f)));
	etb.update();

	EXPECT_CALL(motor, disable(_));
	etb.setLuaAdjustment(NAN);
	etb.update();
	EXPECT_FLOAT_EQ(0, etb.m_outputDuty);

	// Back to normal as soon as the input is
	EXPECT_CALL(motor, enable());
	EXPECT_CALL(motor, set(::testing::FloatNear(0.1f, 0.001f)));
	etb.setLuaAdjustment(0);
	etb.update();
	EXPECT_TRUE(std::isfinite(etb.getPidState().iTerm));
}

// A throttle that was configured and then isn't must stop driving its motor
TEST(etb, reconfiguredAwayStopsDrivingMotor) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	// Strict: each time the throttle can't initialize, the motor is disabled once and any other call fails the test
	StrictMock<MockMotor> motor;

	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	EtbController etb;
	ASSERT_TRUE(etb.init(DC_Throttle1, &motor, &engineConfiguration->etb, nullptr, true));

	// Throttle function removed
	EXPECT_CALL(motor, disable(_));
	EXPECT_FALSE(etb.init(DC_None, nullptr, nullptr, nullptr, true));
	etb.setOutput(25.0f);

	// Throttle still selected, but the pedal is gone so it can't initialize
	ASSERT_TRUE(etb.init(DC_Throttle1, &motor, &engineConfiguration->etb, nullptr, true));
	EXPECT_CALL(motor, disable(_));
	EXPECT_FALSE(etb.init(DC_Throttle1, &motor, &engineConfiguration->etb, nullptr, false));
	etb.setOutput(25.0f);
}

TEST(etb, setOutputValid) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	StrictMock<MockMotor> motor;

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	EtbController etb;
	etb.init(DC_Throttle1, &motor, nullptr, nullptr, true);

	// Should be enabled and value set
	EXPECT_CALL(motor, enable());
	EXPECT_CALL(motor, set(0.25f)).WillOnce(Return(false));

	etb.setOutput(25.0f);
}

TEST(etb, setOutputValid2) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	StrictMock<MockMotor> motor;

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	EtbController etb;
	etb.init(DC_Throttle1, &motor, nullptr, nullptr, true);

	// Should be enabled and value set
	EXPECT_CALL(motor, enable());
	EXPECT_CALL(motor, set(-0.25f)).WillOnce(Return(false));

	etb.setOutput(-25.0f);
}

TEST(etb, setOutputOutOfRangeHigh) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	StrictMock<MockMotor> motor;

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	EtbController etb;
	etb.init(DC_Throttle1, &motor, nullptr, nullptr, true);

	// Should be enabled and value set
	EXPECT_CALL(motor, enable());
	EXPECT_CALL(motor, set(0.90f));

	// Off scale - should get clamped to 90%
	etb.setOutput(110);
}

TEST(etb, setOutputOutOfRangeLow) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	StrictMock<MockMotor> motor;

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	EtbController etb;
	etb.init(DC_Throttle1, &motor, nullptr, nullptr, true);

	// Should be enabled and value set
	EXPECT_CALL(motor, enable());
	EXPECT_CALL(motor, set(-0.90f));

	// Off scale - should get clamped to -90%
	etb.setOutput(-110);
}

TEST(etb, setOutputPauseControl) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	StrictMock<MockMotor> motor;

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	EtbController etb;
	etb.init(DC_Throttle1, &motor, nullptr, nullptr, true);

	// Pause control - should get no output
	engineConfiguration->pauseEtbControl = true;

	// Disable should be called, and set shouldn't be called
	EXPECT_CALL(motor, disable(_));

	etb.setOutput(25.0f);
}

TEST(etb, setOutputLimpHome) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	StrictMock<MockMotor> motor;

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	EtbController etb;
	etb.init(DC_Throttle1, &motor, nullptr, nullptr, true);

	// Should be disabled when in ETB limp mode
	EXPECT_CALL(motor, disable(_));

	// Trip a fatal error
	getLimpManager()->fatalError();

	etb.setOutput(25.0f);
}

TEST(etb, closedLoopPid) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	pid_s pid = {};
	pid.pFactor = 5;
	pid.maxValue = 75;
	pid.minValue = -60;

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	EtbController etb;
	etb.init(DC_Throttle1, nullptr, &pid, nullptr, true);

	// Disable autotune for now
	engine->etbAutoTune = false;

	// Setpoint greater than actual, should be positive output
	EXPECT_FLOAT_EQ(etb.getClosedLoop(50, 40).value_or(-1), 50);
	// Likewise but negative
	EXPECT_FLOAT_EQ(etb.getClosedLoop(50, 52).value_or(-1), -10);

	// Test PID limiting
	EXPECT_FLOAT_EQ(etb.getClosedLoop(50, 70).value_or(-1), -60);
	EXPECT_FLOAT_EQ(etb.getClosedLoop(50, 30).value_or(-1), 75);
}

TEST(etb, jamDetection) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	MockIgnitionController ignController;

	EXPECT_CALL(ignController, getIgnState).WillRepeatedly(Return(true));

	// This only works when the ignition is on!
	engine->module<IgnitionController>().set(&ignController);

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	// Limit of 5%, 1 second
	engineConfiguration->etbJamDetectThreshold = 5;
	engineConfiguration->etbJamTimeout = 1;

	EtbController etb;
	etb.init(DC_Throttle1, nullptr, nullptr, nullptr, true);

	setTimeNowUs(0);

	// Reset timer while under error limit
	etb.checkJam(10, 14);
	EXPECT_EQ(etb.jamTimer, 0);
	EXPECT_FALSE(etb.jamDetected);

	// Start a jam
	etb.checkJam(10, 16);

	// Just under time limit, no jam yet
	setTimeNowUs(0.9e6);
	etb.checkJam(10, 16);
	EXPECT_NEAR(etb.jamTimer, 0.9f, 1e-3);
	EXPECT_FALSE(etb.jamDetected);

	// Above the time limit, jam detected!
	setTimeNowUs(1.1e6);
	etb.checkJam(10, 16);
	EXPECT_TRUE(etb.jamDetected);
}

TEST(etb, openLoopThrottle) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// Redundant TPS & accelerator pedal required for init
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0, true);

	EtbController etb;
	etb.init(DC_Throttle1, nullptr, nullptr, nullptr, true);

	// Map [0, 100] -> [-50, 50]
	setLinearCurve(config->etbBiasBins, 0, 100);
	setLinearCurve(config->etbBiasValues, -50, 50);

	// due to rounding (scaled integer table storage) some of these values are funny
	EXPECT_NEAR(-50, etb.getOpenLoop(0).value_or(-1), EPS4D);
	EXPECT_NEAR(-24.975, etb.getOpenLoop(25).value_or(-1), EPS4D);
	EXPECT_NEAR(0, etb.getOpenLoop(50).value_or(-1), EPS4D);
	EXPECT_NEAR(24.975, etb.getOpenLoop(75).value_or(-1), EPS4D);
	EXPECT_NEAR(50, etb.getOpenLoop(100).value_or(-1), EPS4D);
}

// The core safety property of torque-model mode: the pedal table value is the *maximum*
// allowed throttle. The torque model may ask for less, but never more than the driver's pedal.
TEST(etb, torqueModelPedalIsSafetyCap) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	StrictMock<MockTorqueModel> tm;
	engine->module<TorqueModel>().set(&tm);

	EtbController etb;

	float tmRequest = 0;
	EXPECT_CALL(tm, getThrottleRequest()).WillRepeatedly([&tmRequest]() { return tmRequest; });

	// Torque model asks for less than the pedal cap -> torque model wins
	tmRequest = 30;
	EXPECT_FLOAT_EQ(30, etb.getSetpointEtbTorqueModel(80));

	// Torque model asks for exactly the pedal cap -> either, returns the cap
	tmRequest = 80;
	EXPECT_FLOAT_EQ(80, etb.getSetpointEtbTorqueModel(80));

	// Torque model asks for MORE than the pedal cap -> clamped to the pedal (safety!)
	tmRequest = 95;
	EXPECT_FLOAT_EQ(80, etb.getSetpointEtbTorqueModel(80));

	// Even a wildly out-of-range torque model request can't exceed the pedal cap
	tmRequest = 1000;
	EXPECT_FLOAT_EQ(80, etb.getSetpointEtbTorqueModel(80));

	// Pedal closed -> throttle commanded closed no matter what the model wants (driver lift)
	tmRequest = 100;
	EXPECT_FLOAT_EQ(0, etb.getSetpointEtbTorqueModel(0));
}

// With the torque model enabled, getSetpoint() must route through the torque model path
// and still enforce the pedal-as-maximum safety cap end to end.
TEST(etb, torqueModelSetpointPedalCap) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->enableTorqueModel = true;
	// Take idle/min position out of the picture so we can check exact values
	engineConfiguration->etbMinimumPosition = 0;

	// Must have TPS & PPS initialized for ETB setup
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);

	StrictMock<MockTorqueModel> tm;
	engine->module<TorqueModel>().set(&tm);

	// Torque model is pinned to full throttle for the whole test
	EXPECT_CALL(tm, getThrottleRequest()).WillRepeatedly(Return(100.0f));

	EtbController etb;

	// Pedal map passes the pedal value straight through as the cap
	StrictMock<MockVp3d> pedalMap;
	EXPECT_CALL(pedalMap, getValue(_, _)).WillRepeatedly([](float, float pedal) { return pedal; });
	etb.init(DC_Throttle1, nullptr, nullptr, &pedalMap, true);

	// Throttle is capped at the pedal even though the model wants 100%
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0.0f, true);
	EXPECT_FLOAT_EQ(0, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 40.0f, true);
	EXPECT_FLOAT_EQ(40, etb.getSetpoint().value_or(-1));
	Sensor::setMockValue(SensorType::AcceleratorPedal, 100.0f, true);
	EXPECT_FLOAT_EQ(99, etb.getSetpoint().value_or(-1));

	// A failed pedal sensor sanitizes to 0 -> throttle forced closed even though model wants 100%
	Sensor::resetMockValue(SensorType::AcceleratorPedal);
	EXPECT_FLOAT_EQ(0, etb.getSetpoint().value_or(-1));
}

// The torque model path must not bypass the existing downstream safety clamps.
TEST(etb, torqueModelRespectsMaxPosition) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->enableTorqueModel = true;
	engineConfiguration->etbMaximumPosition = 90;

	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 100.0f, true);

	StrictMock<MockTorqueModel> tm;
	engine->module<TorqueModel>().set(&tm);

	// Both pedal cap and torque model want full throttle...
	EXPECT_CALL(tm, getThrottleRequest()).WillRepeatedly(Return(100.0f));

	EtbController etb;
	StrictMock<MockVp3d> pedalMap;
	EXPECT_CALL(pedalMap, getValue(_, _)).WillRepeatedly([](float, float pedal) { return pedal; });
	etb.init(DC_Throttle1, nullptr, nullptr, &pedalMap, true);

	// ...but the user-configured maximum still clamps to 90%
	EXPECT_FLOAT_EQ(90, etb.getSetpoint().value_or(-1));
}

// The ETB rev limiter must still taper the throttle in torque-model mode.
TEST(etb, torqueModelRespectsRevLimit) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->enableTorqueModel = true;
	engineConfiguration->etbRevLimitStart = 5000;
	engineConfiguration->etbRevLimitRange = 750;
	// Take min position out of the picture so full cut reads as exactly 0
	engineConfiguration->etbMinimumPosition = 0;

	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0.0f, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 80.0f, true);

	StrictMock<MockTorqueModel> tm;
	engine->module<TorqueModel>().set(&tm);

	// Pedal cap and torque model both at 80%
	EXPECT_CALL(tm, getThrottleRequest()).WillRepeatedly(Return(80.0f));

	EtbController etb;
	StrictMock<MockVp3d> pedalMap;
	EXPECT_CALL(pedalMap, getValue(_, _)).WillRepeatedly([](float, float pedal) { return pedal; });
	etb.init(DC_Throttle1, nullptr, nullptr, &pedalMap, true);

	// Below threshold, unadjusted
	Sensor::setMockValue(SensorType::Rpm, 1000);
	EXPECT_NEAR(80, etb.getSetpoint().value_or(-1), 1e-4);

	// Middle of taper range, half throttle
	Sensor::setMockValue(SensorType::Rpm, 5375);
	EXPECT_NEAR(40, etb.getSetpoint().value_or(-1), 1e-4);

	// Past the limit, throttle driven closed
	Sensor::setMockValue(SensorType::Rpm, 6000);
	EXPECT_NEAR(0, etb.getSetpoint().value_or(-1), 1e-4);
}

TEST(etb, openLoopNonThrottle) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// Redundant TPS & accelerator pedal required for init
	Sensor::setMockValue(SensorType::Tps1Primary, 0);
	Sensor::setMockValue(SensorType::Tps1, 0, true);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 0, true);

	EtbController etb;
	etb.init(DC_Wastegate, nullptr, nullptr, nullptr, false);

	// Map [0, 100] -> [-50, 50]
	setLinearCurve(config->etbBiasBins, 0, 100);
	setLinearCurve(config->etbBiasValues, -50, 50);

	// Should all return 0, as non-throttles don't use open loop table
	EXPECT_EQ(0, etb.getOpenLoop(0).value_or(-1));
	EXPECT_EQ(0, etb.getOpenLoop(25).value_or(-1));
	EXPECT_EQ(0, etb.getOpenLoop(50).value_or(-1));
	EXPECT_EQ(0, etb.getOpenLoop(75).value_or(-1));
	EXPECT_EQ(0, etb.getOpenLoop(100).value_or(-1));
}

static bool hasStoredDtc(ObdCode code) {
	error_codes_set_s errors;
	getErrorCodes(&errors);

	for (int i = 0; i < errors.count; i++) {
		if (errors.error_codes[i] == code) {
			return true;
		}
	}

	return false;
}

static constexpr ObdCode throttleJamCode = ObdCode::OBD_Throttle_Actuator_Control_Throttle_Body_Range_Performance;
static constexpr ObdCode wastegateJamCode = ObdCode::OBD_Wastegate_Solenoid_A_Range_Performance;

// Runs a controller through its full update() loop, as the ETB thread does
class EtbJam : public ::testing::Test {
protected:
	EngineTestHelper eth{engine_type_e::TEST_ENGINE};
	MockIgnitionController ignController;
	::testing::NiceMock<MockMotor> motor;
	::testing::NiceMock<MockVp3d> pedalMap;
	pid_s pid = {};
	EtbController etb;

	void SetUp() override {
		clearWarnings();

		EXPECT_CALL(ignController, getIgnState).WillRepeatedly(Return(true));
		engine->module<IgnitionController>().set(&ignController);
		getLimpManager()->onIgnitionStateChanged(true);

		Sensor::setMockValue(SensorType::Tps1Primary, 0);
		Sensor::setMockValue(SensorType::Tps1, 50, true);
		Sensor::setMockValue(SensorType::AcceleratorPedal, 50, true);
		Sensor::setMockValue(SensorType::WastegatePosition, 50);
		ON_CALL(pedalMap, getValue).WillByDefault(Return(50));

		engineConfiguration->etbJamDetectThreshold = 5;
		engineConfiguration->etbJamTimeout = 1;
		engineConfiguration->disableEtbWhenEngineStopped = false;
		engine->etbAutoTune = false;

		pid.pFactor = 1;
		pid.minValue = -100;
		pid.maxValue = 100;

		setTimeNowUs(0);
	}

	// Steps the loop in 10ms increments from the current time
	void runFor(float seconds) {
		int steps = seconds * 100;
		for (int i = 0; i < steps; i++) {
			advanceTimeUs(10'000);
			etb.update();
		}
	}

	// Is fuel cut at this RPM because of the fault RPM limit?
	bool faultRevLimitAt(float rpm) {
		getLimpManager()->updateState(rpm, getTimeNowNt());
		auto inj = getLimpManager()->allowInjection();
		return !inj && inj.reason == ClearReason::FaultRevLimit;
	}
};

TEST_F(EtbJam, throttleJamDisablesAndLatches) {
	ASSERT_TRUE(etb.init(DC_Throttle1, &motor, &pid, &pedalMap, true));

	// Tracking the 50% target, motor running
	EXPECT_CALL(motor, enable()).Times(::testing::AtLeast(1));
	runFor(0.5);
	EXPECT_NEAR(etb.m_adjustedTarget, 50, 0.1);
	::testing::Mock::VerifyAndClearExpectations(&motor);

	// Throttle sticks at 20%: just under the timeout, nothing yet
	Sensor::setMockValue(SensorType::Tps1, 20, true);
	runFor(0.95);
	EXPECT_FALSE(etb.jamDetected);
	EXPECT_TRUE(getLimpManager()->allowElectronicThrottle());
	EXPECT_EQ(etb.etbErrorCode, (int8_t)TpsState::None);
	EXPECT_FALSE(hasStoredDtc(throttleJamCode));
	::testing::Mock::VerifyAndClearExpectations(&motor);

	// Past the timeout it trips, then stays off
	EXPECT_CALL(motor, disable(_)).Times(::testing::AtLeast(1));
	runFor(0.1);
	EXPECT_TRUE(etb.jamDetected);
	EXPECT_FALSE(getLimpManager()->allowElectronicThrottle());
	EXPECT_TRUE(hasStoredDtc(throttleJamCode));
	::testing::Mock::VerifyAndClearExpectations(&motor);

	// Even once the throttle reads OK again, the motor stays off and the indication stays up
	Sensor::setMockValue(SensorType::Tps1, 50, true);
	EXPECT_CALL(motor, enable()).Times(0);
	EXPECT_CALL(motor, disable(_)).Times(500);
	runFor(5);
	EXPECT_TRUE(etb.jamDetected);
	EXPECT_EQ(etb.etbErrorCode, (int8_t)TpsState::Jammed);
	// The timer holds what it tripped at
	EXPECT_NEAR(etb.jamTimer, 1, 0.02);
	EXPECT_FALSE(getLimpManager()->allowElectronicThrottle());
	EXPECT_TRUE(hasStoredDtc(throttleJamCode));

	// Fault RPM limit cuts fuel above 1500 RPM
	EXPECT_TRUE(faultRevLimitAt(2000));
	EXPECT_FALSE(faultRevLimitAt(1000));
}

TEST_F(EtbJam, throttleJamShowsLimpOnOtherThrottle) {
	ASSERT_TRUE(etb.init(DC_Throttle1, &motor, &pid, &pedalMap, true));

	Sensor::setMockValue(SensorType::Tps2Primary, 0);
	Sensor::setMockValue(SensorType::Tps2, 50, true);
	::testing::NiceMock<MockMotor> motor2;
	EtbController etb2;
	ASSERT_TRUE(etb2.init(DC_Throttle2, &motor2, &pid, &pedalMap, true));

	Sensor::setMockValue(SensorType::Tps1, 20, true);
	runFor(1.1);
	ASSERT_TRUE(etb.jamDetected);

	EXPECT_CALL(motor2, enable()).Times(0);
	etb2.update();
	EXPECT_FALSE(etb2.jamDetected);
	EXPECT_EQ(etb2.etbErrorCode, (int8_t)TpsState::Limp);
}

TEST_F(EtbJam, wastegateJamDoesNotDisableThrottle) {
	ASSERT_TRUE(etb.init(DC_Wastegate, &motor, &pid, nullptr, false));
	etb.setWastegatePosition(50);

	// Wastegate sticks at 20% of a 50% target
	Sensor::setMockValue(SensorType::WastegatePosition, 20);
	runFor(1.1);
	EXPECT_TRUE(etb.jamDetected);
	EXPECT_TRUE(hasStoredDtc(wastegateJamCode));
	EXPECT_FALSE(hasStoredDtc(throttleJamCode));

	// Wastegate motor latched off, even once it reads OK
	Sensor::setMockValue(SensorType::WastegatePosition, 50);
	EXPECT_CALL(motor, enable()).Times(0);
	EXPECT_CALL(motor, disable(_)).Times(100);
	runFor(1);
	EXPECT_TRUE(etb.jamDetected);
	EXPECT_EQ(etb.etbErrorCode, (int8_t)TpsState::Jammed);

	// Throttle not inhibited, no fault RPM limit
	EXPECT_TRUE(getLimpManager()->allowElectronicThrottle());
	EXPECT_FALSE(faultRevLimitAt(2000));

	StrictMock<MockMotor> throttleMotor;
	EtbController throttle;
	ASSERT_TRUE(throttle.init(DC_Throttle1, &throttleMotor, &pid, &pedalMap, true));
	EXPECT_CALL(throttleMotor, enable());
	EXPECT_CALL(throttleMotor, set(_));
	throttle.update();
	EXPECT_EQ(throttle.etbErrorCode, (int8_t)TpsState::None);
}

TEST_F(EtbJam, noFalseTripInNormalOperation) {
	ASSERT_TRUE(etb.init(DC_Throttle1, &motor, &pid, &pedalMap, true));

	EXPECT_CALL(motor, disable(_)).Times(0);

	// Tracking within the threshold
	Sensor::setMockValue(SensorType::Tps1, 46, true);
	runFor(3);

	// Repeated transients over the threshold, each shorter than the timeout
	for (int i = 0; i < 5; i++) {
		Sensor::setMockValue(SensorType::Tps1, 20, true);
		runFor(0.8);
		Sensor::setMockValue(SensorType::Tps1, 50, true);
		runFor(0.1);
	}

	EXPECT_FALSE(etb.jamDetected);
	EXPECT_EQ(etb.etbErrorCode, (int8_t)TpsState::None);
	EXPECT_TRUE(getLimpManager()->allowElectronicThrottle());
	EXPECT_FALSE(hasStoredDtc(throttleJamCode));
	EXPECT_FALSE(faultRevLimitAt(2000));
}

TEST_F(EtbJam, noTripOnFirstLoopWithLargeError) {
	// Pedal held down at key-on: the throttle hasn't moved yet on the first loop
	Sensor::setMockValue(SensorType::Tps1, 0, true);
	setTimeNowUs(100'000'000);
	ASSERT_TRUE(etb.init(DC_Throttle1, &motor, &pid, &pedalMap, true));

	etb.update();
	EXPECT_FALSE(etb.jamDetected);
	EXPECT_TRUE(getLimpManager()->allowElectronicThrottle());
}

TEST_F(EtbJam, ignoreJamProtectionDisablesDetection) {
	ASSERT_TRUE(etb.init(DC_Throttle1, &motor, &pid, &pedalMap, true));
	engine->etbIgnoreJamProtection = true;

	EXPECT_CALL(motor, disable(_)).Times(0);
	Sensor::setMockValue(SensorType::Tps1, 20, true);
	runFor(3);

	EXPECT_FALSE(etb.jamDetected);
	EXPECT_EQ(etb.jamTimer, 0);
	EXPECT_TRUE(getLimpManager()->allowElectronicThrottle());
	EXPECT_FALSE(hasStoredDtc(throttleJamCode));
	EXPECT_FALSE(faultRevLimitAt(2000));
}

// One burn that assigns the pedal and the throttle together sets the throttle up with the pedal: the throttle
// step runs after the sensors step registered it. (It used to run in between, saw no pedal, and left the throttle
// released until the next burn.)
TEST(etb, pedalAndThrottleAssignedInOneBurn) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) {
		cfg->throttlePedalPositionAdcChannel = EFI_ADC_NONE;
		cfg->etbFunctions[0] = DC_None;
		cfg->etbFunctions[1] = DC_None;
	});
	ASSERT_FALSE(Sensor::hasSensor(SensorType::AcceleratorPedalPrimary));

	StrictMock<MockEtb> mocks[ETB_COUNT];
	for (int i = 0; i < ETB_COUNT; i++) {
		engine->etbControllers[i] = &mocks[i];
	}

	EXPECT_CALL(mocks[0], init(DC_Throttle1, _, &engineConfiguration->etb, Ne(nullptr), true)).WillOnce(Return(true));
	EXPECT_CALL(mocks[0], isEtbMode()).WillOnce(Return(true));
	EXPECT_CALL(mocks[1], init(DC_None, nullptr, nullptr, _, true)).WillOnce(Return(false));

	engineConfiguration->throttlePedalPositionAdcChannel = EFI_ADC_0;
	engineConfiguration->etbFunctions[0] = DC_Throttle1;
	incrementGlobalConfigurationVersion();

	EXPECT_TRUE(Sensor::hasSensor(SensorType::AcceleratorPedalPrimary));
}
