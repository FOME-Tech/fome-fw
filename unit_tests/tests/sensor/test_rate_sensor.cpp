#include "pch.h"

#include "rate_sensor.h"
#include "fallback_sensor.h"
#include "proxy_sensor.h"

namespace {
// A rate-tracking sensor the tests feed directly
struct TestRateSensor final : public RateSensor<StoredValueSensor> {
	TestRateSensor(SensorType type, efidur_t interval, efidur_t timeout)
		: RateSensor<StoredValueSensor>(interval, type, timeout) {}

	void set(float value) {
		setValidValue(value, getTimeNowNt());
	}
};

class SensorRate : public ::testing::Test {
protected:
	void SetUp() override {
		Sensor::resetRegistry();
		setTimeNowUs(1'000'000);
	}

	void TearDown() override {
		Sensor::resetRegistry();
	}
};
} // namespace

TEST_F(SensorRate, FirstRateAfterAnInterval) {
	TestRateSensor dut(SensorType::Clt, MS2NT(50), MS2NT(1000));
	ASSERT_TRUE(dut.Register());

	// One reading: nothing to compare against yet
	dut.set(10);
	EXPECT_FALSE(Sensor::getRate(SensorType::Clt).Valid);

	// Too soon after it
	advanceTimeUs(20'000);
	dut.set(11);
	EXPECT_FALSE(Sensor::getRate(SensorType::Clt).Valid);

	// 50 ms after the first: 5 units in 0.05 s
	advanceTimeUs(30'000);
	dut.set(15);
	auto rate = Sensor::getRate(SensorType::Clt);
	ASSERT_TRUE(rate.Valid);
	EXPECT_NEAR(rate.Value, 100, 1e-3);
}

// A consumer faster than the sensor sees the rate held, not zero between readings
TEST_F(SensorRate, HeldBetweenIntervals) {
	TestRateSensor dut(SensorType::Clt, MS2NT(50), MS2NT(1000));
	ASSERT_TRUE(dut.Register());

	dut.set(10);
	advanceTimeUs(50'000);
	dut.set(15); // 100/s

	// Readings within the next interval don't move it
	advanceTimeUs(10'000);
	dut.set(20);
	EXPECT_NEAR(Sensor::getRate(SensorType::Clt).value_or(0), 100, 1e-3);
	advanceTimeUs(30'000);
	EXPECT_NEAR(Sensor::getRate(SensorType::Clt).value_or(0), 100, 1e-3);

	// The next one taken 50 ms after the last reference does: 10 units in 0.05 s
	advanceTimeUs(10'000);
	dut.set(25);
	EXPECT_NEAR(Sensor::getRate(SensorType::Clt).value_or(0), 200, 1e-3);
}

TEST_F(SensorRate, InvalidReadingHasNoRate) {
	TestRateSensor dut(SensorType::Clt, MS2NT(50), MS2NT(1000));
	ASSERT_TRUE(dut.Register());

	dut.set(10);
	advanceTimeUs(50'000);
	dut.set(15);
	ASSERT_TRUE(Sensor::getRate(SensorType::Clt).Valid);

	dut.invalidate();
	EXPECT_FALSE(Sensor::getRate(SensorType::Clt).Valid);

	// Starts over: the first reading after has nothing to compare against
	advanceTimeUs(50'000);
	dut.set(100);
	EXPECT_FALSE(Sensor::getRate(SensorType::Clt).Valid);
	advanceTimeUs(50'000);
	dut.set(101);
	EXPECT_NEAR(Sensor::getRate(SensorType::Clt).value_or(0), 20, 1e-3);
}

// A rate across a gap where the sensor timed out would average over time nobody saw. Start over.
TEST_F(SensorRate, TimeoutDropsRateAndStartsOver) {
	TestRateSensor dut(SensorType::Clt, MS2NT(50), MS2NT(100));
	ASSERT_TRUE(dut.Register());

	dut.set(10);
	advanceTimeUs(50'000);
	dut.set(15);
	ASSERT_TRUE(Sensor::getRate(SensorType::Clt).Valid);

	advanceTimeUs(200'000);
	EXPECT_FALSE(Sensor::get(SensorType::Clt).Valid);
	EXPECT_FALSE(Sensor::getRate(SensorType::Clt).Valid);

	dut.set(50);
	EXPECT_FALSE(Sensor::getRate(SensorType::Clt).Valid);
	advanceTimeUs(50'000);
	dut.set(51);
	EXPECT_NEAR(Sensor::getRate(SensorType::Clt).value_or(0), 20, 1e-3);
}

TEST_F(SensorRate, SensorWithoutRateTracking) {
	MockSensor dut(SensorType::Clt);
	ASSERT_TRUE(dut.Register());

	dut.set(10);
	advanceTimeUs(50'000);
	dut.set(15);

	EXPECT_TRUE(Sensor::get(SensorType::Clt).Valid);
	EXPECT_FALSE(Sensor::getRate(SensorType::Clt).Valid);
}

TEST_F(SensorRate, UnregisteredSensor) {
	auto rate = Sensor::getRate(SensorType::Clt);
	EXPECT_FALSE(rate.Valid);
	EXPECT_EQ(rate.Code, UnexpectedCode::Configuration);
}

TEST_F(SensorRate, MockedRate) {
	// A mocked reading has no rate of its own
	Sensor::setMockValue(SensorType::Clt, 50);
	EXPECT_FALSE(Sensor::getRate(SensorType::Clt).Valid);

	Sensor::setMockRate(SensorType::Clt, 3);
	EXPECT_NEAR(Sensor::getRate(SensorType::Clt).value_or(0), 3, 1e-6);

	// Still no rate without a valid reading
	Sensor::setInvalidMockValue(SensorType::Clt);
	EXPECT_FALSE(Sensor::getRate(SensorType::Clt).Valid);

	// Resetting the mock clears the rate too
	Sensor::setMockValue(SensorType::Clt, 50);
	Sensor::resetMockValue(SensorType::Clt);
	Sensor::setMockValue(SensorType::Clt, 50);
	EXPECT_FALSE(Sensor::getRate(SensorType::Clt).Valid);
}

TEST_F(SensorRate, MockedRateOverridesARealOne) {
	TestRateSensor dut(SensorType::Clt, MS2NT(50), MS2NT(1000));
	ASSERT_TRUE(dut.Register());
	dut.set(10);
	advanceTimeUs(50'000);
	dut.set(15);

	Sensor::setMockRate(SensorType::Clt, -7);
	EXPECT_NEAR(Sensor::getRate(SensorType::Clt).value_or(0), -7, 1e-6);

	Sensor::resetAllMocks();
	EXPECT_NEAR(Sensor::getRate(SensorType::Clt).value_or(0), 100, 1e-3);
}

TEST_F(SensorRate, TooManyMockedRates) {
	Sensor::setMockRate(SensorType::Clt, 1);
	Sensor::setMockRate(SensorType::Iat, 1);
	Sensor::setMockRate(SensorType::Tps1, 1);
	Sensor::setMockRate(SensorType::Map, 1);
	// Re-mocking one already in the table doesn't take another slot
	Sensor::setMockRate(SensorType::Clt, 2);

	EXPECT_FATAL_ERROR(Sensor::setMockRate(SensorType::Rpm, 1));
}

// The combined MAP sensor reports the rate of whichever sensor it's reading, never a mix
TEST_F(SensorRate, FallbackForwardsTheSensorItReads) {
	TestRateSensor fast(SensorType::MapFast, MS2NT(50), MS2NT(1000));
	MockSensor slow(SensorType::MapSlow);
	FallbackSensor map(SensorType::Map, SensorType::MapFast, SensorType::MapSlow);
	ASSERT_TRUE(fast.Register());
	ASSERT_TRUE(slow.Register());
	ASSERT_TRUE(map.Register());

	slow.set(100);
	fast.set(100);
	advanceTimeUs(50'000);
	slow.set(110);
	fast.set(110);
	EXPECT_NEAR(Sensor::getRate(SensorType::Map).value_or(0), 200, 1e-3);

	// Fast MAP drops out: the slow sensor has no rate, so neither does MAP
	fast.invalidate();
	EXPECT_TRUE(Sensor::get(SensorType::Map).Valid);
	EXPECT_FALSE(Sensor::getRate(SensorType::Map).Valid);

	Sensor::setMockRate(SensorType::MapSlow, 30);
	EXPECT_NEAR(Sensor::getRate(SensorType::Map).value_or(0), 30, 1e-6);
}

TEST_F(SensorRate, ProxyForwards) {
	TestRateSensor real(SensorType::Tps1, MS2NT(50), MS2NT(1000));
	ProxySensor proxy(SensorType::DriverThrottleIntent);
	proxy.setProxiedSensor(SensorType::Tps1);
	ASSERT_TRUE(real.Register());
	ASSERT_TRUE(proxy.Register());

	real.set(10);
	advanceTimeUs(50'000);
	real.set(20);
	EXPECT_NEAR(Sensor::getRate(SensorType::DriverThrottleIntent).value_or(0), 200, 1e-3);
}

TEST(SensorRateRpm, RpmProvidesItsOwnRate) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	Sensor::resetMockValue(SensorType::Rpm);

	engine->rpmCalculator.setRpmValue(1000);
	engine->rpmCalculator.rpmRate = 250;

	EXPECT_NEAR(Sensor::getRate(SensorType::Rpm).value_or(0), 250, 1e-6);
}
