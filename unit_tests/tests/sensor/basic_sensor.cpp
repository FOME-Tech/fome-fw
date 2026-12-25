#include "pch.h"

#include "stored_value_sensor.h"

class SensorBasic : public ::testing::Test {
protected:
	void SetUp() override {
		Sensor::resetRegistry();
	}

	void TearDown() override {
		Sensor::resetRegistry();
		Sensor::inhibitTimeouts(false);
	}
};

TEST_F(SensorBasic, Registry) {
	// Create a sensor - but don't register it
	MockSensor dut(SensorType::Tps1);

	// Expect not to find it
	{
		auto s = Sensor::getSensorOfType(SensorType::Tps1);
		EXPECT_FALSE(s);
	}

	// Register the sensor now
	EXPECT_TRUE(dut.Register());

	// It should now get us back our sensor
	{
		auto s = Sensor::getSensorOfType(SensorType::Tps1);
		EXPECT_EQ(s, &dut);
	}

	// Reset - it should now be gone!
	Sensor::resetRegistry();

	{
		auto s = Sensor::getSensorOfType(SensorType::Tps1);
		EXPECT_FALSE(s);
	}
}

TEST_F(SensorBasic, DoubleRegister) {
	// Create a sensor, register it
	MockSensor dut(SensorType::Tps1);
	ASSERT_TRUE(dut.Register());

	// And then do it again!
	MockSensor dut2(SensorType::Tps1);
	EXPECT_FATAL_ERROR(dut2.Register());

	// Make sure that we get the first DUT back - not the second
	auto shouldBeDut = Sensor::getSensorOfType(SensorType::Tps1);
	EXPECT_EQ(shouldBeDut, &dut);
	EXPECT_NE(shouldBeDut, &dut2);
}

TEST_F(SensorBasic, DoubleRegisterSameSensor) {
	// Create a sensor, register it
	MockSensor dut(SensorType::Tps1);
	ASSERT_TRUE(dut.Register());

	// And then do it again!
	EXPECT_NO_FATAL_ERROR(dut.Register());

	// Make sure that we get the first DUT back - not the second
	auto shouldBeDut = Sensor::getSensorOfType(SensorType::Tps1);
	EXPECT_EQ(shouldBeDut, &dut);
}

TEST_F(SensorBasic, Unregister) {
	MockSensor dut1(SensorType::Tps1);
	MockSensor dut2(SensorType::Tps1);

	EXPECT_FALSE(Sensor::hasSensor(SensorType::Tps1));

	EXPECT_TRUE(dut1.Register());
	EXPECT_TRUE(Sensor::hasSensor(SensorType::Tps1));
	EXPECT_EQ(Sensor::getSensorOfType(SensorType::Tps1), &dut1);

	// unregister() on an unregistered sensor does nothing
	dut2.unregister();
	EXPECT_TRUE(Sensor::hasSensor(SensorType::Tps1));
	EXPECT_EQ(Sensor::getSensorOfType(SensorType::Tps1), &dut1);

	// unregister() on a registered sensor removes it
	dut1.unregister();
	EXPECT_FALSE(Sensor::hasSensor(SensorType::Tps1));
	EXPECT_EQ(Sensor::getSensorOfType(SensorType::Tps1), nullptr);
}

TEST_F(SensorBasic, SensorNotInitialized) {
	auto result = Sensor::get(SensorType::Clt);

	EXPECT_FALSE(result.Valid);
}

TEST_F(SensorBasic, SensorInitialized) {
	MockSensor dut(SensorType::Clt);
	ASSERT_TRUE(dut.Register());

	// Check before init - make sure it isn't set yet
	auto result = Sensor::get(SensorType::Clt);
	ASSERT_FALSE(result.Valid);

	// Set a value
	dut.set(75);

	// Make sure now it's set
	auto result2 = Sensor::get(SensorType::Clt);
	EXPECT_TRUE(result2.Valid);
	EXPECT_FLOAT_EQ(result2.Value, 75);
}

TEST_F(SensorBasic, NonFiniteIsInvalid) {
	MockSensor dut(SensorType::Clt);

	for (float bad : {NAN, -NAN, INFINITY, -INFINITY}) {
		dut.set(25);
		EXPECT_FLOAT_EQ(25, dut.get().value_or(-1));

		// Not a reading, and the old one mustn't stay either
		dut.set(bad);
		EXPECT_FALSE(dut.get().Valid);
	}

	// Recovers with the next good reading
	dut.set(26);
	EXPECT_FLOAT_EQ(26, dut.get().value_or(-1));
}

TEST_F(SensorBasic, HasSensor) {
	MockSensor dut(SensorType::Clt);

	// Check that we don't have the sensor
	ASSERT_FALSE(Sensor::hasSensor(SensorType::Clt));

	// Register it
	ASSERT_TRUE(dut.Register());

	// Now we should!
	ASSERT_TRUE(Sensor::hasSensor(SensorType::Clt));

	// Check that we can have the sensor report that it's missing
	dut.setHasSensor(false);
	ASSERT_FALSE(Sensor::hasSensor(SensorType::Clt));
}

TEST_F(SensorBasic, HasSensorMock) {
	// Check that we don't have the sensor
	ASSERT_FALSE(Sensor::hasSensor(SensorType::Clt));

	// Mock the sensor - this should count as having it
	Sensor::setMockValue(SensorType::Clt, 25);

	// Now we should!
	ASSERT_TRUE(Sensor::hasSensor(SensorType::Clt));
}

TEST_F(SensorBasic, FindByName) {
	ASSERT_EQ(SensorType::Clt, findSensorTypeByName("Clt"));
	ASSERT_EQ(SensorType::Clt, findSensorTypeByName("cLT"));
	ASSERT_EQ(SensorType::Tps1, findSensorTypeByName("tps1"));

	ASSERT_EQ(SensorType::Invalid, findSensorTypeByName("bogus sensor"));
}

TEST_F(SensorBasic, StallDoesntCountTowardsAge) {
	// MockSensor times out after 50ms
	setTimeNowUs(1'000'000);
	MockSensor stale(SensorType::Clt);
	MockSensor fresh(SensorType::Tps1);

	// An input that stopped long ago, and one still updating: 20ms old when the stall begins
	stale.set(60);
	advanceTimeUs(100'000);
	fresh.set(40);
	advanceTimeUs(20'000);
	EXPECT_FALSE(stale.get());
	EXPECT_TRUE(fresh.get());

	// A flash write stalls the CPU for far longer than the timeout, so nothing updates
	Sensor::inhibitTimeouts(true);
	advanceTimeUs(2'500'000);

	// While it lasts, each is as old as when it began
	auto freshResult = fresh.get();
	EXPECT_TRUE(freshResult);
	EXPECT_FLOAT_EQ(40, freshResult.Value);
	EXPECT_FALSE(stale.get()) << "its last reading mustn't come back";

	// Inhibiting again while stalled changes nothing
	Sensor::inhibitTimeouts(true);
	EXPECT_TRUE(fresh.get());

	// Once it's over, the stall doesn't count: still 20ms old, and ageing from here
	Sensor::inhibitTimeouts(false);
	EXPECT_TRUE(fresh.get());
	EXPECT_FALSE(stale.get());
	advanceTimeUs(25'000);
	EXPECT_TRUE(fresh.get()) << "45ms old";
	advanceTimeUs(10'000);
	EXPECT_FALSE(fresh.get()) << "55ms old";

	// A reading from after the stall ages as usual
	fresh.set(41);
	advanceTimeUs(40'000);
	EXPECT_TRUE(fresh.get());
	advanceTimeUs(20'000);
	EXPECT_FALSE(fresh.get());
}
