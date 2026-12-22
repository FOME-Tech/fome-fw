#include "pch.h"

#include "frequency_sensor.h"
#include "sensor_type.h"
#include "identity_func.h"

class FrequencySensorTest : public ::testing::Test {
public:
	// Same timeout as the firmware's frequency sensors: slower than 2 Hz reads invalid
	FrequencySensorTest()
		: dut(SensorType::FuelEthanolPercent, MS2NT(500)) {}

	void SetUp() override {
		// If somehow prodcode will be unwrapped for test it MAYBE! will fire with error.
		// At least we must init FlexSensor somehow
		dut.initIfValid(Gpio::A0, identityFunction, 0.1f);
	}

	/*
	 *  This method must simulate some amount periods of square-wave
	 *  and fire callback on every falling edge.
	 *  (as Sensor works by falling edge)
	 */
	void generatePwm(EngineTestHelper& eth, float freqHz, int periods = 1000) {
		auto period = (1 / freqHz);

		for (auto i = 0; i < periods; i++) {
			eth.moveTimeForwardSec(period);
			dut.onEdge(getTimeNowNt());
		}
	}

	FrequencySensor dut;
};

/*
 *  Sensor must take PWM input on "valid" frequency and generate any input.
 */
TEST_F(FrequencySensorTest, testValidWithPwm) {
	ASSERT_TRUE(dut.Register());
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// Should be invalid - not set yet
	{
		auto s = Sensor::get(SensorType::FuelEthanolPercent);
		EXPECT_FALSE(s.Valid);
	}

	generatePwm(eth, 10);

	// Should be valid, correct frequency
	{
		auto s = Sensor::get(SensorType::FuelEthanolPercent);
		EXPECT_TRUE(s.Valid);
		EXPECT_NEAR(s.Value, 10, 1e-3);
	}
}

// A burn that leaves the pin alone keeps the sensor; moving or removing the pin releases it
TEST_F(FrequencySensorTest, deInitOnlyWhenPinChanges) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	ASSERT_TRUE(dut.Register());

	dut.deInit(Gpio::A0);
	EXPECT_EQ(&dut, Sensor::getSensorOfType(SensorType::FuelEthanolPercent));

	// Still on the same pin, nothing to restart
	dut.initIfValid(Gpio::A0, identityFunction, 0.1f);
	EXPECT_EQ(&dut, Sensor::getSensorOfType(SensorType::FuelEthanolPercent));

	dut.deInit(Gpio::Unassigned);
	EXPECT_EQ(nullptr, Sensor::getSensorOfType(SensorType::FuelEthanolPercent));
}

// The first edge has nothing to measure from: the second gives the frequency straight away, rather than the filter
// ramping up to it from 0
TEST_F(FrequencySensorTest, firstPeriodIsNotRampedUp) {
	ASSERT_TRUE(dut.Register());
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	generatePwm(eth, 100, 1);
	EXPECT_FALSE(Sensor::get(SensorType::FuelEthanolPercent).Valid) << "one edge is no period";

	generatePwm(eth, 100, 1);
	auto s = Sensor::get(SensorType::FuelEthanolPercent);
	EXPECT_TRUE(s.Valid);
	EXPECT_NEAR(s.Value, 100, 1e-2);
}

// A gap longer than the timeout (the signal stopped, or the CPU stalled while an F4 writes flash) isn't a period:
// once edges come back the reading picks up where the signal is, without dipping
TEST_F(FrequencySensorTest, gapIsNotAPeriod) {
	ASSERT_TRUE(dut.Register());
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	generatePwm(eth, 100);
	EXPECT_NEAR(Sensor::get(SensorType::FuelEthanolPercent).Value, 100, 1e-2);

	eth.moveTimeForwardSec(2.4);
	EXPECT_FALSE(Sensor::get(SensorType::FuelEthanolPercent).Valid) << "timed out during the gap";

	// The edge that ends the gap, then the first real period
	dut.onEdge(getTimeNowNt());
	generatePwm(eth, 100, 1);
	auto s = Sensor::get(SensorType::FuelEthanolPercent);
	EXPECT_TRUE(s.Valid);
	EXPECT_NEAR(s.Value, 100, 1e-2);
}
