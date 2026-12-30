#include "pch.h"

#include "boost_control.h"

using ::testing::_;
using ::testing::StrictMock;

TEST(BoostControl, Setpoint) {
	MockVp3d targetMap;

	// Just pass TPS input to output
	EXPECT_CALL(targetMap, getValue(_, _)).WillRepeatedly([](float xRpm, float tps) { return tps; });

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->boostType = CLOSED_LOOP;

	BoostController bc;

	// Should return unexpected without a pedal map cfg'd
	EXPECT_EQ(bc.getSetpoint(), unexpected);

	// Now init with mock target map
	bc.init(nullptr, nullptr, &targetMap, nullptr);

	// Should still return unxepected since TPS is invalid
	EXPECT_EQ(bc.getSetpoint(), unexpected);

	// Configure TPS, should get passthru of tps value
	Sensor::setMockValue(SensorType::DriverThrottleIntent, 35.0f);
	EXPECT_FLOAT_EQ(bc.getSetpoint().value_or(-1), 35.0f);

	// Back in open loop mode, setpoint should be 0
	engineConfiguration->boostType = OPEN_LOOP;
	EXPECT_FLOAT_EQ(bc.getSetpoint().value_or(-1), 0);
}

TEST(BoostControl, ObservePlant) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	BoostController bc;

	Sensor::resetMockValue(SensorType::Map);
	// Check that invalid MAP returns unexpected
	EXPECT_EQ(bc.observePlant(), unexpected);

	// Test valid MAP value
	Sensor::setMockValue(SensorType::Map, 150);

	EXPECT_FLOAT_EQ(bc.observePlant().value_or(0), 150.0f);
}

TEST(BoostControl, OpenLoop) {
	MockVp3d openMap;

	// Just pass MAP input to output
	EXPECT_CALL(openMap, getValue(_, _)).WillRepeatedly([](float xRpm, float tps) { return tps; });

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	BoostController bc;

	// Without table set, should return unexpected
	EXPECT_EQ(bc.getOpenLoop(0), unexpected);

	bc.init(nullptr, &openMap, nullptr, nullptr);

	// Should pass TPS value thru
	Sensor::setMockValue(SensorType::DriverThrottleIntent, 47.0f);
	EXPECT_FLOAT_EQ(bc.getOpenLoop(0).value_or(-1), 47.0f);
}

TEST(BoostControl, TestClosedLoop) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	BoostController bc;

	pid_s pidCfg = {
			1,
			0,
			0, // P controller, easier to test
			0, // no offset
			-100,
			100, // min/max output
			0	 // alignment pad
	};

	bc.init(nullptr, nullptr, nullptr, &pidCfg);

	// Enable closed loop
	engineConfiguration->boostType = CLOSED_LOOP;
	// Minimum 75kpa
	engineConfiguration->minimumBoostClosedLoopMap = 75;

	// At 0 RPM, closed loop is disabled
	Sensor::setMockValue(SensorType::Rpm, 0);
	EXPECT_EQ(0, bc.getClosedLoop(150, 100).value_or(-1000));

	// Stopped engine, disable closed loop
	Sensor::setMockValue(SensorType::Rpm, 0);
	EXPECT_EQ(0, bc.getClosedLoop(150, 50).value_or(-1000));

	// With RPM, we should get an output
	Sensor::setMockValue(SensorType::Rpm, 1000);
	// Actual is below target -> positive output
	EXPECT_FLOAT_EQ(50, bc.getClosedLoop(150, 100).value_or(-1000));
	// MAP below target -> returns 0, closed loop disabled
	EXPECT_FLOAT_EQ(0, bc.getClosedLoop(150, 50).value_or(-1000));
	// Actual is above target -> negative output
	EXPECT_FLOAT_EQ(-25.0f, bc.getClosedLoop(150, 175).value_or(-1000));

	// Can't be calculated -> invalid, so that the safe duty is used
	EXPECT_FALSE(bc.getClosedLoop(NAN, 175).Valid);
	EXPECT_FLOAT_EQ(-25.0f, bc.getClosedLoop(150, 175).value_or(-1000));

	// Disabling closed loop should return 0
	engineConfiguration->boostType = OPEN_LOOP;
	EXPECT_FLOAT_EQ(0, bc.getClosedLoop(150, 175).value_or(-1000));
}

// The logged closed loop part is a scaled integer, which must not limit the range or resolution of the real output
TEST(BoostControl, ClosedLoopFullRange) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	BoostController bc;

	pid_s pidCfg = {
			1,
			0,
			0, // P controller, easier to test
			0, // no offset
			-100,
			100, // min/max output
			0	 // alignment pad
	};

	bc.init(nullptr, nullptr, nullptr, &pidCfg);
	engineConfiguration->boostType = CLOSED_LOOP;
	engineConfiguration->minimumBoostClosedLoopMap = 75;
	Sensor::setMockValue(SensorType::Rpm, 3000);

	// Far below target: full positive correction
	EXPECT_FLOAT_EQ(100, bc.getClosedLoop(300, 150).value_or(-1000));
	EXPECT_FLOAT_EQ(100, bc.boostControllerClosedLoopPart);

	// Far above target: the correction must not wrap around to positive
	EXPECT_FLOAT_EQ(-70, bc.getClosedLoop(150, 220).value_or(-1000));
	EXPECT_FLOAT_EQ(-70, bc.boostControllerClosedLoopPart);
	EXPECT_FLOAT_EQ(-100, bc.getClosedLoop(150, 300).value_or(-1000));
	EXPECT_FLOAT_EQ(-100, bc.boostControllerClosedLoopPart);

	// Small corrections aren't rounded away
	EXPECT_NEAR(0.2f, bc.getClosedLoop(150, 149.8f).value_or(-1000), 1e-3);
}

// Averaged MAP updates slower than the boost loop, so D comes from MAP's own rate of change
TEST(BoostControl, DTermFromMapRate) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	BoostController bc;

	pid_s pidCfg = {
			0,
			0,
			0.1f, // D only
			0,	  // no offset
			-100,
			100, // min/max output
			0	 // alignment pad
	};

	bc.init(nullptr, nullptr, nullptr, &pidCfg);
	engineConfiguration->boostType = CLOSED_LOOP;
	engineConfiguration->minimumBoostClosedLoopMap = 75;
	Sensor::setMockValue(SensorType::Rpm, 3000);
	Sensor::setMockValue(SensorType::Map, 140);

	// MAP rising at 200 kPa/s: error falling at 200/s, D = 0.1 * -200
	Sensor::setMockRate(SensorType::Map, 200);
	EXPECT_NEAR(-20, bc.getClosedLoop(150, 140).value_or(-1000), 1e-3);
	// Held while MAP's reading doesn't change: not zero between readings
	EXPECT_NEAR(-20, bc.getClosedLoop(150, 140).value_or(-1000), 1e-3);

	// Without a MAP rate, the PID differentiates the error itself: unchanged error, no D
	Sensor::resetMockValue(SensorType::Map);
	Sensor::setMockValue(SensorType::Map, 140);
	EXPECT_NEAR(0, bc.getClosedLoop(150, 140).value_or(-1000), 1e-3);
}

TEST(BoostControl, SetOutput) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->isBoostControlEnabled = true;

	StrictMock<MockPwm> pwm;
	StrictMock<MockEtb> etb;
	BoostController bc;

	// ETB wastegate position & PWM should both be set
	EXPECT_CALL(etb, setWastegatePosition(25.0f));
	EXPECT_CALL(pwm, setSimplePwmDutyCycle(0.25f));

	// Don't crash if not init'd (don't deref null ptr m_pwm)
	EXPECT_NO_THROW(bc.setOutput(25.0f));

	// Init with mock PWM device and ETB
	bc.init(&pwm, nullptr, nullptr, nullptr);
	engine->etbControllers[0] = &etb;

	bc.setOutput(25.0f);
}

TEST(BoostControl, TargetTrackedWhileInactive) {
	MockVp3d targetMap;

	// Just pass TPS input to output
	EXPECT_CALL(targetMap, getValue(_, _)).WillRepeatedly([](float xRpm, float tps) { return tps; });

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->boostType = CLOSED_LOOP;
	engineConfiguration->boostControlMinRpm = 2000;

	BoostController bc;

	// No target computed yet
	EXPECT_EQ(bc.getLastTarget(), unexpected);

	bc.init(nullptr, nullptr, &targetMap, nullptr);

	// Below min RPM: controller sits at safe duty, but the target still follows the table
	Sensor::setMockValue(SensorType::Rpm, 1000);
	Sensor::setMockValue(SensorType::DriverThrottleIntent, 40);
	bc.onFastCallback();
	EXPECT_FLOAT_EQ(40, bc.getLastTarget().value_or(-1));
	EXPECT_NEAR(40, bc.boostControlTarget, 0.1f);

	Sensor::setMockValue(SensorType::DriverThrottleIntent, 60);
	bc.onFastCallback();
	EXPECT_FLOAT_EQ(60, bc.getLastTarget().value_or(-1));
	EXPECT_NEAR(60, bc.boostControlTarget, 0.1f);

	// Target lookup fails -> target invalid, not stale
	Sensor::resetMockValue(SensorType::DriverThrottleIntent);
	bc.onFastCallback();
	EXPECT_EQ(bc.getLastTarget(), unexpected);
}
