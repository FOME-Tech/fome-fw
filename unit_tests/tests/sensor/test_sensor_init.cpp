#include "pch.h"

#include "unit_test_framework.h"
#include "init.h"
#include "functional_sensor.h"

static void postToFuncSensor(Sensor* s, float value) {
	static_cast<FunctionalSensor*>(s)->postRawValue(value, getTimeNowNt());
}

#define EXPECT_POINT_VALID(s, raw, expect)                                                                             \
	{                                                                                                                  \
		postToFuncSensor(s, raw);                                                                                      \
		auto res = s->get();                                                                                           \
		EXPECT_TRUE(res.Valid);                                                                                        \
		EXPECT_NEAR(res.Value, expect, EPS2D);                                                                         \
	}

#define EXPECT_POINT_INVALID(s, raw)                                                                                   \
	{                                                                                                                  \
		postToFuncSensor(s, raw);                                                                                      \
		auto res = s->get();                                                                                           \
		EXPECT_FALSE(res.Valid);                                                                                       \
	}

TEST(SensorInit, Tps) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->tps1_1AdcChannel = EFI_ADC_2;
	engineConfiguration->tpsMin = 200; // 1 volt
	engineConfiguration->tpsMax = 800; // 4 volts

	initTps();

	// Ensure the sensors were registered
	auto s = const_cast<Sensor*>(Sensor::getSensorOfType(SensorType::Tps1Primary));
	ASSERT_NE(nullptr, s);

	// Test in range
	EXPECT_POINT_VALID(s, 1.0f, 0.0f);	// closed throttle
	EXPECT_POINT_VALID(s, 2.5f, 50.0f); // half throttle
	EXPECT_POINT_VALID(s, 4.0f, 100.0f) // full throttle

	// Test out of range
	EXPECT_POINT_INVALID(s, 0.0f);
	EXPECT_POINT_INVALID(s, 5.0f);

	// Test that the passthru (redundant sensor) is working
	EXPECT_POINT_VALID(s, 2.5f, 50.0f);
	EXPECT_NEAR(50.0f, Sensor::get(SensorType::Tps1).value_or(-1), EPS2D);
}

TEST(SensorInit, TpsValuesTooClose) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->tps1_1AdcChannel = EFI_ADC_2;

	// Should fail, 0.49 volts apart
	engineConfiguration->tpsMin = 200; // 1.00 volt
	engineConfiguration->tpsMax = 298; // 1.49 volts
	EXPECT_FATAL_ERROR(initTps());
	Sensor::resetRegistry();

	// Should fail, -0.49 volts apart
	engineConfiguration->tpsMin = 298; // 1.49 volt
	engineConfiguration->tpsMax = 200; // 1.00 volts
	EXPECT_FATAL_ERROR(initTps());
	Sensor::resetRegistry();

	// Should succeed, 0.51 volts apart
	engineConfiguration->tpsMin = 200; // 1.00 volt
	engineConfiguration->tpsMax = 302; // 1.51 volts
	EXPECT_NO_FATAL_ERROR(initTps());
	Sensor::resetRegistry();

	// Should succeed, -0.51 volts apart
	engineConfiguration->tpsMin = 302; // 1.51 volt
	engineConfiguration->tpsMax = 200; // 1.00 volts
	EXPECT_NO_FATAL_ERROR(initTps());
	Sensor::resetRegistry();

	// With no pin, it should be ok that they are the same
	// Should succeed, -0.51 volts apart
	engineConfiguration->tps1_1AdcChannel = EFI_ADC_NONE;
	engineConfiguration->tpsMin = 200; // 1.00 volt
	engineConfiguration->tpsMax = 200; // 1.00 volts
	EXPECT_NO_FATAL_ERROR(initTps());
	Sensor::resetRegistry();

	// Test a random bogus pin index, shouldn't fail
	engineConfiguration->tps1_1AdcChannel = static_cast<adc_channel_e>(EFI_ADC_ERROR);
	engineConfiguration->tpsMin = 200; // 1.00 volt
	engineConfiguration->tpsMax = 200; // 1.00 volt
	EXPECT_NO_FATAL_ERROR(initTps());
	Sensor::resetRegistry();

	// de-init and re-init should also work without error
	EXPECT_NO_FATAL_ERROR(deinitTps());
	EXPECT_NO_FATAL_ERROR(initTps());
}

TEST(SensorInit, TpsBadCalibrationRawStillAvailable) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->tps1_1AdcChannel = EFI_ADC_2;

	// Calibration values too close together (bad calibration)
	engineConfiguration->tpsMin = 200; // 1.00 volt
	engineConfiguration->tpsMax = 210; // 1.05 volts

	EXPECT_FATAL_ERROR(initTps());

	// Even with bad calibration, the primary sensor should be registered
	// so that raw voltage is available for user calibration
	auto s = Sensor::getSensorOfType(SensorType::Tps1Primary);
	ASSERT_NE(nullptr, s);

	// Post a raw voltage value and confirm it's readable
	postToFuncSensor(const_cast<Sensor*>(s), 2.5f);
	EXPECT_NEAR(2.5f, s->getRaw(), EPS2D);

	// But the combined redundant sensor should NOT be registered
	// (bad calibration means we can't trust the converted value)
	EXPECT_EQ(nullptr, Sensor::getSensorOfType(SensorType::Tps1));

	deinitTps();
}

TEST(SensorInit, TpsRedundantWithBothSensors) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->tps1_1AdcChannel = EFI_ADC_2;

	// Configure both primary and secondary TPS
	engineConfiguration->tpsMin = 200; // 1 volt
	engineConfiguration->tpsMax = 800; // 4 volts
	engineConfiguration->tps1_2AdcChannel = EFI_ADC_1;
	engineConfiguration->tps1SecondaryMin = 800; // 4 volts (reversed)
	engineConfiguration->tps1SecondaryMax = 200; // 1 volt

	initTps();

	// Both individual sensors should be registered
	auto pri = const_cast<Sensor*>(Sensor::getSensorOfType(SensorType::Tps1Primary));
	auto sec = const_cast<Sensor*>(Sensor::getSensorOfType(SensorType::Tps1Secondary));
	ASSERT_NE(nullptr, pri);
	ASSERT_NE(nullptr, sec);

	// The combined redundant sensor should also be registered
	ASSERT_TRUE(Sensor::hasSensor(SensorType::Tps1));

	// Post values to both sensors - they should agree at 50%
	EXPECT_POINT_VALID(pri, 2.5f, 50.0f);
	EXPECT_POINT_VALID(sec, 2.5f, 50.0f);

	// Combined sensor should return the average
	EXPECT_NEAR(50.0f, Sensor::get(SensorType::Tps1).value_or(-1), EPS2D);
}

TEST(SensorInit, TpsPrimaryOnlyNoSecondary) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->tps1_1AdcChannel = EFI_ADC_2;

	// Only primary configured (secondary channel left as EFI_ADC_NONE)
	engineConfiguration->tpsMin = 200; // 1 volt
	engineConfiguration->tpsMax = 800; // 4 volts
	engineConfiguration->tps1_2AdcChannel = EFI_ADC_NONE;

	initTps();

	// Primary should be registered
	auto pri = const_cast<Sensor*>(Sensor::getSensorOfType(SensorType::Tps1Primary));
	ASSERT_NE(nullptr, pri);

	// Secondary should NOT be registered
	EXPECT_EQ(nullptr, Sensor::getSensorOfType(SensorType::Tps1Secondary));

	// Combined sensor should still work (passthrough from primary)
	ASSERT_TRUE(Sensor::hasSensor(SensorType::Tps1));

	EXPECT_POINT_VALID(pri, 2.5f, 50.0f);
	EXPECT_NEAR(50.0f, Sensor::get(SensorType::Tps1).value_or(-1), EPS2D);
}

TEST(SensorInit, TpsIdenticalSensorsRejected) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->tps1_1AdcChannel = EFI_ADC_2;

	// Configure both primary and secondary with identical calibration
	engineConfiguration->tpsMin = 200;
	engineConfiguration->tpsMax = 800;
	engineConfiguration->tps1_2AdcChannel = EFI_ADC_1;
	engineConfiguration->tps1SecondaryMin = 200; // same as primary
	engineConfiguration->tps1SecondaryMax = 800; // same as primary

	// Should trigger firmware error for identical sensors
	EXPECT_FATAL_ERROR(initTps());

	deinitTps();
}

TEST(SensorInit, TpsDeinitReinit) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->tps1_1AdcChannel = EFI_ADC_2;

	engineConfiguration->tpsMin = 200;
	engineConfiguration->tpsMax = 800;

	initTps();

	// Sensor should exist
	ASSERT_NE(nullptr, Sensor::getSensorOfType(SensorType::Tps1Primary));
	ASSERT_TRUE(Sensor::hasSensor(SensorType::Tps1));

	auto tps1Primary = Sensor::getSensorOfType(SensorType::Tps1Primary);

	// Nothing changed: the sensors stay as they are
	deinitTps();
	EXPECT_EQ(tps1Primary, Sensor::getSensorOfType(SensorType::Tps1Primary));
	EXPECT_TRUE(Sensor::hasSensor(SensorType::Tps1));
	initTps();
	EXPECT_EQ(tps1Primary, Sensor::getSensorOfType(SensorType::Tps1Primary));

	// Unassigned: the sensors are released
	auto channel = engineConfiguration->tps1_1AdcChannel;
	engineConfiguration->tps1_1AdcChannel = EFI_ADC_NONE;
	deinitTps();
	EXPECT_EQ(nullptr, Sensor::getSensorOfType(SensorType::Tps1Primary));
	EXPECT_FALSE(Sensor::hasSensor(SensorType::Tps1));

	// Assigned again: reinit should work
	engineConfiguration->tps1_1AdcChannel = channel;
	initTps();
	ASSERT_NE(nullptr, Sensor::getSensorOfType(SensorType::Tps1Primary));
	ASSERT_TRUE(Sensor::hasSensor(SensorType::Tps1));

	// And the sensor should still function
	auto s = const_cast<Sensor*>(Sensor::getSensorOfType(SensorType::Tps1Primary));
	EXPECT_POINT_VALID(s, 2.5f, 50.0f);
}

TEST(SensorInit, Pedal) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->throttlePedalPositionAdcChannel = EFI_ADC_0;
	engineConfiguration->throttlePedalUpVoltage = 1;
	engineConfiguration->throttlePedalWOTVoltage = 4;

	initTps();

	// Ensure the sensors were registered
	auto s = const_cast<Sensor*>(Sensor::getSensorOfType(SensorType::AcceleratorPedalPrimary));
	ASSERT_NE(nullptr, s);

	// Test in range
	EXPECT_POINT_VALID(s, 1.0f, 0.0f);	// closed throttle
	EXPECT_POINT_VALID(s, 2.5f, 50.0f); // half throttle
	EXPECT_POINT_VALID(s, 4.0f, 100.0f) // full throttle

	// Test out of range
	EXPECT_POINT_INVALID(s, 0.0f);
	EXPECT_POINT_INVALID(s, 5.0f);

	// Test that the passthru (redundant sensor) is working
	EXPECT_POINT_VALID(s, 2.5f, 50.0f);
	EXPECT_NEAR(50.0f, Sensor::get(SensorType::AcceleratorPedal).value_or(-1), EPS2D);
}

TEST(SensorInit, ClutchPosition) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->clutchPositionSensor = EFI_ADC_0;
	engineConfiguration->clutchPositionUpVoltage = 1;
	engineConfiguration->clutchPositionDownVoltage = 4;

	initTps();

	auto s = const_cast<Sensor*>(Sensor::getSensorOfType(SensorType::ClutchPosition));
	ASSERT_NE(nullptr, s);

	// In range
	EXPECT_POINT_VALID(s, 1.0f, 0.0f);	 // released
	EXPECT_POINT_VALID(s, 2.5f, 50.0f);	 // half
	EXPECT_POINT_VALID(s, 4.0f, 100.0f); // on the floor

	// Just inside the fault limits
	EXPECT_POINT_VALID(s, 0.71f, -9.666f);
	EXPECT_POINT_VALID(s, 4.29f, 109.666f);

	// Beyond -10% / +110%
	EXPECT_POINT_INVALID(s, 0.69f);
	EXPECT_POINT_INVALID(s, 4.31f);

	// Raw voltage still reported
	EXPECT_NEAR(4.31f, Sensor::getRaw(SensorType::ClutchPosition), EPS4D);
}

TEST(SensorInit, ClutchPositionInverted) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// Voltage falls as the pedal is pressed
	engineConfiguration->clutchPositionSensor = EFI_ADC_0;
	engineConfiguration->clutchPositionUpVoltage = 4;
	engineConfiguration->clutchPositionDownVoltage = 1;

	initTps();

	auto s = const_cast<Sensor*>(Sensor::getSensorOfType(SensorType::ClutchPosition));
	ASSERT_NE(nullptr, s);

	EXPECT_POINT_VALID(s, 4.0f, 0.0f);
	EXPECT_POINT_VALID(s, 1.0f, 100.0f);
	EXPECT_POINT_INVALID(s, 4.31f);
	EXPECT_POINT_INVALID(s, 0.69f);
}

TEST(SensorInit, DriverIntentNoPedal) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->tps1_1AdcChannel = EFI_ADC_2;

	// We have no pedal - so we should get the TPS
	engineConfiguration->throttlePedalPositionAdcChannel = EFI_ADC_NONE;

	initTps();

	ASSERT_TRUE(Sensor::hasSensor(SensorType::Tps1));
	// Ensure a sensor got set
	ASSERT_TRUE(Sensor::hasSensor(SensorType::DriverThrottleIntent));

	// Set values so we can identify which one got proxied
	Sensor::setMockValue(SensorType::Tps1, 25);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 75);

	// Should get the TPS
	EXPECT_EQ(Sensor::get(SensorType::DriverThrottleIntent).Value, 25);
}

TEST(SensorInit, DriverIntentWithPedal) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->tps1_1AdcChannel = EFI_ADC_2;

	// We have a pedal, so we should get it
	engineConfiguration->throttlePedalPositionAdcChannel = EFI_ADC_0;

	initTps();

	// Ensure a sensor got set
	ASSERT_TRUE(Sensor::hasSensor(SensorType::DriverThrottleIntent));

	// Set values so we can identify which one got proxied
	Sensor::setMockValue(SensorType::Tps1, 25);
	Sensor::setMockValue(SensorType::AcceleratorPedal, 75);

	// Should get the pedal
	EXPECT_EQ(Sensor::get(SensorType::DriverThrottleIntent).Value, 75);
}

TEST(SensorInit, OilPressure) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->oilPressure.hwChannel = EFI_ADC_0;
	engineConfiguration->oilPressure.v1 = 1;
	engineConfiguration->oilPressure.v2 = 4;
	engineConfiguration->oilPressure.value1 = 0;
	engineConfiguration->oilPressure.value2 = 1000;

	initFluidPressure();

	// Ensure the sensors were registered
	auto s = const_cast<Sensor*>(Sensor::getSensorOfType(SensorType::OilPressure));
	ASSERT_NE(nullptr, s);

	// Test in range
	EXPECT_POINT_VALID(s, 1.0f, 0.0f);	 // minimum
	EXPECT_POINT_VALID(s, 2.5f, 500.0f); // mid
	EXPECT_POINT_VALID(s, 4.0f, 1000.0f) // maximium

	// Test out of range
	EXPECT_POINT_INVALID(s, 0.0f);
	EXPECT_POINT_INVALID(s, 5.0f);
}

TEST(SensorInit, Clt) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// 2003 neon sensor
	engineConfiguration->clt.config = {0, 30, 100, 32500, 7550, 700, 2700};
	engineConfiguration->clt.adcChannel = EFI_ADC_6;

	initThermistors();

	// Ensure the sensors were registered
	auto s = const_cast<Sensor*>(Sensor::getSensorOfType(SensorType::Clt));
	ASSERT_NE(nullptr, s);

	// Test in range
	EXPECT_POINT_VALID(s, 4.61648f, 0.0f); // minimum - 0C
	EXPECT_POINT_VALID(s, 3.6829f, 30.0f); // mid - 30C
	EXPECT_POINT_VALID(s, 1.0294f, 100.0f) // maximium - 100C

	// Test out of range
	EXPECT_POINT_INVALID(s, 0.0f);
	EXPECT_POINT_INVALID(s, 5.0f);
}

TEST(SensorInit, Lambda) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// No channel -> no sensor
	initLambda();
	EXPECT_EQ(nullptr, Sensor::getSensorOfType(SensorType::Lambda1));
	EXPECT_EQ(nullptr, Sensor::getSensorOfType(SensorType::Lambda2));

	// Channel -> sensor
	engineConfiguration->afr.hwChannel = EFI_ADC_0;
	initLambda();
	EXPECT_NE(nullptr, Sensor::getSensorOfType(SensorType::Lambda1));
	EXPECT_EQ(nullptr, Sensor::getSensorOfType(SensorType::Lambda2));

	// Channel 2 -> sensor 2
	engineConfiguration->afr.hwChannel2 = EFI_ADC_1;
	initLambda();
	EXPECT_NE(nullptr, Sensor::getSensorOfType(SensorType::Lambda1));
	EXPECT_NE(nullptr, Sensor::getSensorOfType(SensorType::Lambda2));
}

// The analog and CAN widebands both register as lambda 1 and 2: whichever a burn stops using has to let go of them
// first
TEST(SensorInit, LambdaControllerTypeFollowsBurn) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->canReadEnabled = true;
	engineConfiguration->canWriteEnabled = true;
	engineConfiguration->widebandMode = WidebandMode::Analog;
	// Still assigned while a CAN type is selected
	engineConfiguration->afr.hwChannel = EFI_ADC_0;
	engineConfiguration->afr.hwChannel2 = EFI_ADC_1;
	incrementGlobalConfigurationVersion();

	auto analog1 = Sensor::getSensorOfType(SensorType::Lambda1);
	auto analog2 = Sensor::getSensorOfType(SensorType::Lambda2);
	ASSERT_NE(nullptr, analog1);
	ASSERT_NE(nullptr, analog2);

	for (auto canMode : {WidebandMode::FOMEInternal, WidebandMode::AemXSeries}) {
		engineConfiguration->widebandMode = canMode;
		incrementGlobalConfigurationVersion();

		for (auto type : {SensorType::Lambda1, SensorType::Lambda2, SensorType::Lambda3, SensorType::Lambda4}) {
			EXPECT_NE(nullptr, Sensor::getSensorOfType(type));
		}
		EXPECT_NE(analog1, Sensor::getSensorOfType(SensorType::Lambda1));
		EXPECT_NE(analog2, Sensor::getSensorOfType(SensorType::Lambda2));

		engineConfiguration->widebandMode = WidebandMode::Analog;
		incrementGlobalConfigurationVersion();

		EXPECT_EQ(analog1, Sensor::getSensorOfType(SensorType::Lambda1));
		EXPECT_EQ(analog2, Sensor::getSensorOfType(SensorType::Lambda2));
		EXPECT_EQ(nullptr, Sensor::getSensorOfType(SensorType::Lambda3));
		EXPECT_EQ(nullptr, Sensor::getSensorOfType(SensorType::Lambda4));
	}
}

TEST(SensorInit, Map) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->map.sensor.hwChannel = EFI_ADC_4;

	initMap();

	auto s = Sensor::getSensorOfType(SensorType::Map);
	ASSERT_NE(nullptr, s);

	Sensor::setMockValue(SensorType::MapFast, 25);
	Sensor::setMockValue(SensorType::MapSlow, 75);

	// Should prefer fast MAP
	EXPECT_FLOAT_EQ(25, Sensor::getOrZero(SensorType::Map));

	// But when that fails, should return slow MAP
	Sensor::resetMockValue(SensorType::MapFast);
	EXPECT_FLOAT_EQ(75, Sensor::getOrZero(SensorType::Map));
}

// Removing the MAP input by burn leaves the same sensors as starting without it, for MAP2 as well
TEST(SensorInit, MapRemoved) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->map.sensor.hwChannel = EFI_ADC_4;
	engineConfiguration->map2HwChannel = EFI_ADC_5;
	initMap();
	ASSERT_NE(nullptr, Sensor::getSensorOfType(SensorType::Map));
	ASSERT_NE(nullptr, Sensor::getSensorOfType(SensorType::Map2));

	// Unchanged: nothing goes
	deinitMap();
	EXPECT_NE(nullptr, Sensor::getSensorOfType(SensorType::Map));
	EXPECT_NE(nullptr, Sensor::getSensorOfType(SensorType::Map2));
	initMap();

	// MAP1 removed takes MAP2 with it, even though its input is still set
	engineConfiguration->map.sensor.hwChannel = EFI_ADC_NONE;
	deinitMap();
	initMap();

	for (auto type :
		 {SensorType::Map,
		  SensorType::MapSlow,
		  SensorType::MapFast,
		  SensorType::Map2,
		  SensorType::MapSlow2,
		  SensorType::MapFast2}) {
		EXPECT_EQ(nullptr, Sensor::getSensorOfType(type)) << Sensor::getSensorName(type);
	}

	// And back
	engineConfiguration->map.sensor.hwChannel = EFI_ADC_4;
	deinitMap();
	initMap();
	EXPECT_NE(nullptr, Sensor::getSensorOfType(SensorType::Map));
	EXPECT_NE(nullptr, Sensor::getSensorOfType(SensorType::Map2));
}

TEST(SensorInit, CustomBaroUsesBaroCalibration) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engineConfiguration->mapLowValueVoltage = 0.5f;
	engineConfiguration->mapHighValueVoltage = 4.5f;

	// Use distinct MAP values to catch accidental use of the MAP calibration.
	engineConfiguration->map.sensor.lowValue = 10;
	engineConfiguration->map.sensor.highValue = 300;

	engineConfiguration->baroSensor.hwChannel = EFI_ADC_5;
	engineConfiguration->baroSensor.type = MT_CUSTOM;
	engineConfiguration->baroSensor.lowValue = 80;
	engineConfiguration->baroSensor.highValue = 120;

	initMap();

	auto sensor = const_cast<Sensor*>(Sensor::getSensorOfType(SensorType::BarometricPressure));
	ASSERT_NE(nullptr, sensor);

	EXPECT_POINT_VALID(sensor, 0.5f, 80.0f);
	EXPECT_POINT_VALID(sensor, 2.5f, 100.0f);
	EXPECT_POINT_VALID(sensor, 4.5f, 120.0f);
}

// Throttle inlet and compressor discharge pressure register with their inputs, and go without them
TEST(SensorInit, BoostPressuresRegistered) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	EXPECT_FALSE(Sensor::hasSensor(SensorType::ThrottleInletPressure));
	EXPECT_FALSE(Sensor::hasSensor(SensorType::CompressorDischargePressure));

	engineConfiguration->throttleInletPressureChannel = EFI_ADC_6;
	engineConfiguration->compressorDischargePressureChannel = EFI_ADC_7;
	incrementGlobalConfigurationVersion();
	EXPECT_TRUE(Sensor::hasSensor(SensorType::ThrottleInletPressure));
	EXPECT_TRUE(Sensor::hasSensor(SensorType::CompressorDischargePressure));

	// Unrelated burn: still there, no duplicate registration
	engineConfiguration->tachPulsePerRev = 3;
	incrementGlobalConfigurationVersion();
	EXPECT_FALSE(hasFirmwareError());
	EXPECT_TRUE(Sensor::hasSensor(SensorType::ThrottleInletPressure));

	engineConfiguration->throttleInletPressureChannel = EFI_ADC_NONE;
	engineConfiguration->compressorDischargePressureChannel = EFI_ADC_NONE;
	incrementGlobalConfigurationVersion();
	EXPECT_FALSE(Sensor::hasSensor(SensorType::ThrottleInletPressure));
	EXPECT_FALSE(Sensor::hasSensor(SensorType::CompressorDischargePressure));
}
