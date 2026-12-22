#include "pch.h"

#include "vvt.h"

using ::testing::Return;
using ::testing::StrictMock;

TEST(VVT, Setpoint) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// Set up a mock target map
	StrictMock<MockVp3d> targetMap;
	EXPECT_CALL(targetMap, getValue(4321, 55)).WillRepeatedly(Return(20));

	// Mock necessary inputs
	engine->engineState.fuelingLoad = 55;
	Sensor::setMockValue(SensorType::Rpm, 4321);

	VvtController dut(0, 0, 0);
	dut.init(&targetMap, nullptr);

	setTimeNowUs(0);

	// Test dut
	EXPECT_EQ(20, dut.getSetpoint().value_or(0));

	// Apply position bump
	dut.setTargetOffset(10);
	EXPECT_EQ(20 + 10, dut.getSetpoint().value_or(0));

	// 1.9 seconds: still bumped
	setTimeNowUs(1.9e6);
	EXPECT_EQ(20 + 10, dut.getSetpoint().value_or(0));

	// 2.1 seconds: things go back to normal
	setTimeNowUs(2.1e6);
	EXPECT_EQ(20, dut.getSetpoint().value_or(0));
}

TEST(VVT, SetpointNegativeBump) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	StrictMock<MockVp3d> targetMap;
	EXPECT_CALL(targetMap, getValue(4321, 55)).WillRepeatedly(Return(20));

	engine->engineState.fuelingLoad = 55;
	Sensor::setMockValue(SensorType::Rpm, 4321);

	VvtController dut(0, 0, 0);
	dut.init(&targetMap, nullptr);

	setTimeNowUs(0);
	EXPECT_EQ(20, dut.getSetpoint().value_or(0));

	// Negative bump lowers the target
	dut.setTargetOffset(-10);
	EXPECT_EQ(20 - 10, dut.getSetpoint().value_or(0));

	setTimeNowUs(1.9e6);
	EXPECT_EQ(20 - 10, dut.getSetpoint().value_or(0));

	setTimeNowUs(2.1e6);
	EXPECT_EQ(20, dut.getSetpoint().value_or(0));
}

struct FakeMap : public ValueProvider3D {
	float setpoint;

	float getValue(float xColumn, float yRow) const override {
		return setpoint;
	}
};

TEST(VVT, SetpointHysteresisAdvancingCam) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	FakeMap targetMap;

	VvtController dut(0, 0, 0);
	dut.init(&targetMap, nullptr);

	// 0 position returns unexpected
	targetMap.setpoint = 0;
	EXPECT_EQ(-1000, dut.getSetpoint().value_or(-1000));

	// Between hysteresis still return unexpected
	targetMap.setpoint = 2;
	EXPECT_EQ(-1000, dut.getSetpoint().value_or(-1000));

	// Above hysteresis returns real value
	targetMap.setpoint = 5;
	EXPECT_EQ(5, dut.getSetpoint().value_or(-1000));

	// Between hysteresis still returns valid
	targetMap.setpoint = 2;
	EXPECT_EQ(2, dut.getSetpoint().value_or(-1000));

	// Back under hysteresis retuns unexpected again
	targetMap.setpoint = 0.5;
	EXPECT_EQ(-1000, dut.getSetpoint().value_or(-1000));
}

TEST(VVT, SetpointHysteresisRetardingCam) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->invertVvtControlIntake = true;

	FakeMap targetMap;

	VvtController dut(0, 0, 0);
	dut.init(&targetMap, nullptr);

	// 0 position returns unexpected
	targetMap.setpoint = 0;
	EXPECT_EQ(-1000, dut.getSetpoint().value_or(-1000));

	// Between hysteresis still return unexpected
	targetMap.setpoint = -2;
	EXPECT_EQ(-1000, dut.getSetpoint().value_or(-1000));

	// Above hysteresis returns real value
	targetMap.setpoint = -5;
	EXPECT_EQ(-5, dut.getSetpoint().value_or(-1000));

	// Between hysteresis still returns valid
	targetMap.setpoint = -2;
	EXPECT_EQ(-2, dut.getSetpoint().value_or(-1000));

	// Back under hysteresis retuns unexpected again
	targetMap.setpoint = -0.5;
	EXPECT_EQ(-1000, dut.getSetpoint().value_or(-1000));
}

TEST(VVT, ObservePlant) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engine->triggerCentral.vvtPosition[0][0].t.reset();
	engine->triggerCentral.vvtPosition[0][0].angle = 23;

	VvtController dut(0, 0, 0);
	dut.init(nullptr, nullptr);

	EXPECT_EQ(23, dut.observePlant().value_or(0));
}

TEST(VVT, OpenLoop) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	copyArray(config->vvtOpenLoop[0].bins, {-20, 0, 20, 40, 60, 80, 100, 120});
	copyArray(config->vvtOpenLoop[0].values, {0, 10, 20, 30, 40, 50, 60, 70});

	VvtController dut(0, 0, 0);

	// Check first with oil temperature
	Sensor::resetMockValue(SensorType::Clt);
	Sensor::setMockValue(SensorType::OilTemperature, 20);
	EXPECT_EQ(dut.getOpenLoop(0), 20);
	Sensor::setMockValue(SensorType::OilTemperature, 100);
	EXPECT_EQ(dut.getOpenLoop(0), 60);

	// Both sensors dead, expect 80C value
	Sensor::resetMockValue(SensorType::Clt);
	Sensor::resetMockValue(SensorType::OilTemperature);

	// Check coolant temp
	Sensor::setMockValue(SensorType::Clt, 20);
	EXPECT_EQ(dut.getOpenLoop(0), 20);
	Sensor::setMockValue(SensorType::Clt, 100);
	EXPECT_EQ(dut.getOpenLoop(0), 60);

	// In case you have both, it should us oil T
	Sensor::setMockValue(SensorType::OilTemperature, 40);
	Sensor::setMockValue(SensorType::Clt, 60);
	EXPECT_EQ(dut.getOpenLoop(0), 30);
}

TEST(VVT, ClosedLoopNotInverted) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	VvtController dut(0, 0, 0);
	dut.init(nullptr, nullptr);

	engineConfiguration->auxPid[0].pFactor = 1.5f;
	engineConfiguration->auxPid[0].iFactor = 0;
	engineConfiguration->auxPid[0].dFactor = 0;
	engineConfiguration->auxPid[0].offset = 0;

	// Target of 30 with position 20 should yield positive duty, P=1.5 means 15% duty for 10% error
	EXPECT_EQ(dut.getClosedLoop(30, 20).value_or(0), 15);
}

TEST(VVT, ClosedLoopInverted) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	VvtController dut(0, 0, 0);
	dut.init(nullptr, nullptr);

	engineConfiguration->invertVvtControlIntake = true;
	engineConfiguration->auxPid[0].pFactor = 1.5f;
	engineConfiguration->auxPid[0].iFactor = 0;
	engineConfiguration->auxPid[0].dFactor = 0;
	engineConfiguration->auxPid[0].offset = 0;

	// Target of -30 with position -20 should yield positive duty, P=1.5 means 15% duty for 10% error
	EXPECT_EQ(dut.getClosedLoop(-30, -20).value_or(0), 15);
}

TEST(VVT, ActivationDelayAndRamp) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->vvtActivationDelayMs = 500;
	engineConfiguration->vvtControlMinRpm = 0;
	engineConfiguration->vvtControlMinClt = 0;
	engineConfiguration->vvtOutputMin[0] = 0;
	engineConfiguration->vvtOutputMax[0] = 100;

	// Open loop only, so output is constant whenever control is enabled
	setArrayValues(config->vvtOpenLoop[0].values, 30);
	engineConfiguration->auxPid[0].pFactor = 0;
	engineConfiguration->auxPid[0].iFactor = 0;
	engineConfiguration->auxPid[0].dFactor = 0;
	engineConfiguration->auxPid[0].offset = 0;
	engineConfiguration->auxPid[0].minValue = -50;
	engineConfiguration->auxPid[0].maxValue = 50;

	Sensor::setMockValue(SensorType::Rpm, 1000);
	Sensor::setMockValue(SensorType::Clt, 70);
	Sensor::setMockValue(SensorType::BatteryVoltage, 14);

	FakeMap targetMap;
	targetMap.setpoint = 40;

	::testing::NiceMock<MockPwm> pwm;
	VvtController dut(0, 0, 0);
	dut.init(&targetMap, &pwm);

	// Engine starts at t=1s
	setTimeNowUs(1e6);
	engine->rpmCalculator.setRpmValue(1000);
	ASSERT_TRUE(engine->rpmCalculator.isRunning());

	auto updateAtMs = [&](int msSinceStart) {
		setTimeNowUs(1e6 + 1000 * msSinceStart);
		// Keep the cam position fresh so the controller doesn't time it out
		engine->triggerCentral.vvtPosition[0][0].angle = 0;
		engine->triggerCentral.vvtPosition[0][0].t.reset();
		dut.onFastCallback();
	};

	// Before the activation delay, no control. A fractional-second delay
	// must not truncate to zero.
	updateAtMs(250);
	EXPECT_EQ(0, dut.vvtTarget);
	EXPECT_EQ(0, dut.vvtOutput);
	updateAtMs(499);
	EXPECT_EQ(0, dut.vvtTarget);
	EXPECT_EQ(0, dut.vvtOutput);

	// Past the delay, the target ramps in linearly over 2 seconds from the
	// last disabled update (t=499ms)
	updateAtMs(999);
	EXPECT_NEAR(10, dut.vvtTarget, 0.1);
	EXPECT_EQ(30, dut.vvtOutput);
	updateAtMs(1499);
	EXPECT_NEAR(20, dut.vvtTarget, 0.1);
	EXPECT_EQ(30, dut.vvtOutput);

	// Ramp complete, full target
	updateAtMs(2499);
	EXPECT_NEAR(40, dut.vvtTarget, 0.1);
	updateAtMs(4000);
	EXPECT_NEAR(40, dut.vvtTarget, 0.1);
	EXPECT_EQ(30, dut.vvtOutput);
}

TEST(VVT, CamRateFromMeasurements) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	TriggerCentral::VvtPos pos{};

	// First measurement: nothing to compare against
	setTimeNowUs(1'000'000);
	pos.update(10, getTimeNowNt());
	EXPECT_EQ(0, pos.rate);

	// One engine cycle later (64ms, ~1875 rpm) the cam has advanced 0.16 deg
	advanceTimeUs(64'000);
	pos.update(10.16f, getTimeNowNt());
	EXPECT_NEAR(2.5, pos.rate, 1e-3);

	// Retarding gives a negative rate
	advanceTimeUs(50'000);
	pos.update(9.16f, getTimeNowNt());
	EXPECT_NEAR(-20, pos.rate, 1e-3);

	// A measurement after the previous one has gone stale has no rate
	advanceTimeUs(2'000'000);
	pos.update(20, getTimeNowNt());
	EXPECT_EQ(0, pos.rate);

	// Losing phase sync clears the rate, and the next measurement has nothing to compare against
	advanceTimeUs(50'000);
	pos.update(21, getTimeNowNt());
	EXPECT_NEAR(20, pos.rate, 1e-3);
	pos.invalidate();
	EXPECT_EQ(0, pos.rate);
	advanceTimeUs(50'000);
	pos.update(25, getTimeNowNt());
	EXPECT_EQ(0, pos.rate);
}

static void setDOnlyPid(float dFactor) {
	engineConfiguration->auxPid[0].pFactor = 0;
	engineConfiguration->auxPid[0].iFactor = 0;
	engineConfiguration->auxPid[0].dFactor = dFactor;
	engineConfiguration->auxPid[0].offset = 0;
	engineConfiguration->auxPid[0].minValue = -100;
	engineConfiguration->auxPid[0].maxValue = 100;
}

TEST(VVT, ClosedLoopDTermFromCamRate) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setDOnlyPid(0.1);

	VvtController dut(0, 0, 0);
	dut.init(nullptr, nullptr);

	auto& pos = engine->triggerCentral.vvtPosition[0][0];

	// Cam advancing at 50 deg/s: D brakes it by removing duty
	pos.rate = 50;
	EXPECT_NEAR(-5, dut.getClosedLoop(30, 20).value_or(0), 1e-4);

	// Target changes don't kick D
	EXPECT_NEAR(-5, dut.getClosedLoop(40, 20).value_or(0), 1e-4);
	EXPECT_NEAR(-5, dut.getClosedLoop(10, 20).value_or(0), 1e-4);

	// Cam retarding: D adds duty
	pos.rate = -50;
	EXPECT_NEAR(5, dut.getClosedLoop(30, 20).value_or(0), 1e-4);
}

TEST(VVT, ClosedLoopDTermFromCamRateInverted) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setDOnlyPid(0.1);
	engineConfiguration->invertVvtControlIntake = true;

	VvtController dut(0, 0, 0);
	dut.init(nullptr, nullptr);

	auto& pos = engine->triggerCentral.vvtPosition[0][0];

	// Inverted cam moving negative (the way more duty pushes it) at 50 deg/s: D removes duty
	pos.rate = -50;
	EXPECT_NEAR(-5, dut.getClosedLoop(-30, -20).value_or(0), 1e-4);

	pos.rate = 50;
	EXPECT_NEAR(5, dut.getClosedLoop(-30, -20).value_or(0), 1e-4);
}

// From a log: the cam is measured once per engine cycle while the controller runs every fast
// callback. D used to be zero on every tick but the one where a new measurement landed, where it
// spiked to dFactor / 4ms * step (25% duty per degree with D = 0.1).
TEST(VVT, ClosedLoopNoDTermSpikeOnCamMeasurement) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setDOnlyPid(0.1);

	VvtController dut(0, 0, 0);
	dut.init(nullptr, nullptr);

	auto& pos = engine->triggerCentral.vvtPosition[0][0];

	constexpr int ticksPerCycle = 16;
	constexpr int tickUs = 4000;
	// 0.16 deg per 64ms engine cycle
	constexpr float stepPerCycle = 0.16f;
	constexpr float expectedD = -0.1f * stepPerCycle / (ticksPerCycle * tickUs * 1e-6f);

	setTimeNowUs(1'000'000);
	float angle = 9.0f;

	for (int cycle = 0; cycle < 5; cycle++) {
		pos.update(angle, getTimeNowNt());

		for (int tick = 0; tick < ticksPerCycle; tick++) {
			float out = dut.getClosedLoop(8.6f, pos.angle).value_or(-1000);

			if (cycle == 0) {
				// No rate yet
				EXPECT_EQ(0, out);
			} else {
				// Every tick of the cycle gets the same D, the measurement tick included
				EXPECT_NEAR(expectedD, out, 1e-3) << "cycle " << cycle << " tick " << tick;
			}

			advanceTimeUs(tickUs);
		}

		angle += stepPerCycle;
	}
}
