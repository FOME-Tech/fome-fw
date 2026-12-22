#include "pch.h"
#include "flex_sensor.h"
#include "init.h"

// 100hz = E50
static constexpr float e50Hz = 100;

TEST(FlexConverter, NoRampUpOnFirstReading) {
	FlexConverter dut;

	// The very first reading must be reported as-is: the filter starts out at the value it sees,
	// rather than ramping up towards it from zero over the first second
	EXPECT_NEAR(50, dut.convert(e50Hz).value_or(-1), 1e-3);

	// Steady state stays put
	for (size_t i = 0; i < 100; i++) {
		EXPECT_NEAR(50, dut.convert(e50Hz).value_or(-1), 1e-3);
	}
}

TEST(FlexConverter, PreloadFilter) {
	FlexConverter dut;

	// Last time we ran, the tank had E80 in it
	dut.preloadFilter(80);

	// Sensor now reads E50 - we start from the preloaded value and filter towards the new one
	float first = dut.convert(e50Hz).value_or(-1);
	EXPECT_GT(first, 79);
	EXPECT_LE(first, 80);

	// ~1 second of readings (100hz sensor) is enough to get there
	for (size_t i = 0; i < 100; i++) {
		dut.convert(e50Hz);
	}

	EXPECT_NEAR(50, dut.convert(e50Hz).value_or(-1), 0.1f);
}

TEST(FlexConverter, OutOfRange) {
	FlexConverter dut;

	EXPECT_EQ(UnexpectedCode::Low, dut.convert(40).Code);
	EXPECT_EQ(UnexpectedCode::High, dut.convert(200).Code);
}

// One cycle of a sensor at E50 (100 Hz) and 42.5 C (a 3 ms low pulse): falling edge, then rising edge
static void flexCycle(EngineTestHelper& eth) {
	eth.moveTimeForwardUs(7000);
	onFlexEdge(getTimeNowNt(), false);
	eth.moveTimeForwardUs(3000);
	onFlexEdge(getTimeNowNt(), true);
}

static void expectFlexReading(const char* when) {
	auto flex = Sensor::get(SensorType::FuelEthanolPercent);
	EXPECT_TRUE(flex.Valid) << when;
	EXPECT_NEAR(50, flex.Value, 1) << when;

	auto temp = Sensor::get(SensorType::FuelTemperature);
	EXPECT_TRUE(temp.Valid) << when;
	EXPECT_NEAR(42.5, temp.Value, 1) << when;
}

TEST(FlexSensor, GapIsSkippedOnce) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->flexSensorPin = Gpio::A0;
	initFlexSensor();

	// The fuel temperature filter starts from zero, so give it time to settle
	for (int i = 0; i < 1000; i++) {
		flexCycle(eth);
	}
	expectFlexReading("running");

	// The CPU stalls (an F4 writing flash) between edges: the first edge after measures the whole gap
	eth.moveTimeForwardSec(2.5);
	onFlexEdge(getTimeNowNt(), false);
	expectFlexReading("first period after a gap");
	eth.moveTimeForwardUs(3000);
	onFlexEdge(getTimeNowNt(), true);
	expectFlexReading("after a gap");

	// Or during a pulse, so it's the pulse that measures the gap (and then the period that ends it)
	flexCycle(eth);
	eth.moveTimeForwardUs(7000);
	onFlexEdge(getTimeNowNt(), false);
	eth.moveTimeForwardSec(2.5);
	onFlexEdge(getTimeNowNt(), true);
	expectFlexReading("pulse across a gap");
	// That cycle's falling edge measures the gap too, and the next is back to normal
	flexCycle(eth);
	flexCycle(eth);
	expectFlexReading("after a gap in a pulse");

	// A signal that really is that slow still reads low, at its second period
	eth.moveTimeForwardSec(0.2);
	onFlexEdge(getTimeNowNt(), false);
	EXPECT_TRUE(Sensor::get(SensorType::FuelEthanolPercent).Valid);
	eth.moveTimeForwardSec(0.2);
	onFlexEdge(getTimeNowNt(), false);
	EXPECT_EQ(UnexpectedCode::Low, Sensor::get(SensorType::FuelEthanolPercent).Code);

	engineConfiguration->flexSensorPin = Gpio::Unassigned;
	deInitFlexSensor();
}
