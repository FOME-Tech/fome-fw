/*
 * @file test_fuel_wall_wetting.cpp
 *
 * See also test_accel_enrichment.cpp
 *
 * @date Oct 16, 2019
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

struct MockWallController : public IWallFuelController {
	MOCK_METHOD(bool, getEnable, (), (const, override));
	MOCK_METHOD(float, getAlpha, (), (const, override));
	MOCK_METHOD(float, getBeta, (), (const, override));
};

TEST(fuel, testWallWettingEnrichmentMath) {
	EngineTestHelper eth(engine_type_e::FORD_ASPIRE_1996);

	MockWallController wallController;

	// WW is enabled!
	EXPECT_CALL(wallController, getEnable()).WillRepeatedly(Return(true));

	// 1/2 of fuel remains on walls
	EXPECT_CALL(wallController, getAlpha()).WillRepeatedly(Return(0.5f));

	// 1/4 of fuel is lands on walls
	EXPECT_CALL(wallController, getBeta()).WillRepeatedly(Return(0.25f));

	// install our mock in to the engine
	engine->engineModules.get<WallFuelController>().set(&wallController);

	WallFuel wallFuel;

	// each invocation of 'adjust' changes WallWetting internal state
	EXPECT_NEAR(1.3333, wallFuel.adjust(1), EPS4D);
	EXPECT_NEAR(1.1111, wallFuel.adjust(1), EPS4D);
	EXPECT_NEAR(1.0370, wallFuel.adjust(1), EPS4D);
	EXPECT_NEAR(1.0123, wallFuel.adjust(1), EPS4D);

	// get to steady state
	for (size_t i = 0; i < 50; i++) {
		wallFuel.adjust(1);
	}

	EXPECT_NEAR(1, wallFuel.adjust(1), EPS4D);

	// now run half the fuel
	EXPECT_NEAR(0.3333, wallFuel.adjust(0.5), EPS4D);
	EXPECT_NEAR(0.4444, wallFuel.adjust(0.5), EPS4D);
	EXPECT_NEAR(0.4815, wallFuel.adjust(0.5), EPS4D);
	EXPECT_NEAR(0.4938, wallFuel.adjust(0.5), EPS4D);

	for (size_t i = 0; i < 50; i++) {
		wallFuel.adjust(0.5);
	}

	EXPECT_NEAR(0.5, wallFuel.adjust(0.5), EPS4D);
}

TEST(fuel, testWallWettingEnrichmentScheduling) {

	EngineTestHelper eth(engine_type_e::FORD_ASPIRE_1996);
	engineConfiguration->isFasterEngineSpinUpEnabled = false;

	setCrankOperationMode();

	eth.setTriggerType(trigger_type_e::TT_ONE);

	eth.fireTriggerEvents2(/* count */ 4, 25 /* ms */);
	ASSERT_EQ(1200, Sensor::getOrZero(SensorType::Rpm)) << "RPM";

	int expectedInvocationCounter = 1;

	for (int i = 0; i < 4; i++) {
		ASSERT_EQ(expectedInvocationCounter, engine->injectionEvents.elements[i].getWallFuel().invocationCounter);
	}

	// Cylinder 5 doesn't exist - shouldn't have been called!
	ASSERT_EQ(0, engine->injectionEvents.elements[5].getWallFuel().invocationCounter);

	eth.engine.periodicFastCallback();
	eth.engine.periodicFastCallback();
	eth.engine.periodicFastCallback();

	// still same 1 per cylinder - wall wetting is NOT invoked from 'periodicFastCallback'
	for (int i = 0; i < 4; i++) {
		ASSERT_EQ(expectedInvocationCounter, engine->injectionEvents.elements[i].getWallFuel().invocationCounter);
	}

	// Cylinder 5 doesn't exist - shouldn't have been called!
	ASSERT_EQ(0, engine->injectionEvents.elements[5].getWallFuel().invocationCounter);
}

struct TestWallController : public WallFuelController {
	using WallFuelController::computeBeta;
	using WallFuelController::computeTau;
};

static void setupWallScaling() {
	engineConfiguration->complexWallModel = true;

	// Flat curves, so that anything that varies with temperature comes from the scaling
	setArrayValues(config->wwTauCltValues, 0.4f);
	setArrayValues(config->wwBetaCltValues, 0.2f);
	setArrayValues(config->wwTauMapValues, 1.0f);
	setArrayValues(config->wwBetaMapValues, 1.0f);
}

TEST(WallWettingScaling, DefaultLeavesCurvesUnchanged) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setupWallScaling();
	TestWallController dut;

	for (float clt : {-40, 0, 20, 50, 80, 110}) {
		Sensor::setMockValue(SensorType::Clt, clt);
		EXPECT_NEAR(0.4f, dut.computeTau(), 1e-4) << clt;
		EXPECT_NEAR(0.2f, dut.computeBeta(), 1e-4) << clt;
	}
}

TEST(WallWettingScaling, ColdAndWarmAreIndependentAndBlend) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setupWallScaling();
	TestWallController dut;

	engineConfiguration->wwAmountCold = 200;
	engineConfiguration->wwAmountWarm = 50;
	engineConfiguration->wwDurationCold = 150;
	engineConfiguration->wwDurationWarm = 100;

	// Cold settings only, at and below 20C
	for (float clt : {-40, 20}) {
		Sensor::setMockValue(SensorType::Clt, clt);
		EXPECT_NEAR(0.4f, dut.computeBeta(), 1e-4) << clt;
		EXPECT_NEAR(0.6f, dut.computeTau(), 1e-4) << clt;
	}

	// Halfway between
	Sensor::setMockValue(SensorType::Clt, 50);
	EXPECT_NEAR(0.25f, dut.computeBeta(), 1e-4);
	EXPECT_NEAR(0.5f, dut.computeTau(), 1e-4);

	// Warm settings only, at and above 80C
	for (float clt : {80, 110}) {
		Sensor::setMockValue(SensorType::Clt, clt);
		EXPECT_NEAR(0.1f, dut.computeBeta(), 1e-4) << clt;
		EXPECT_NEAR(0.4f, dut.computeTau(), 1e-4) << clt;
	}
}

TEST(WallWettingScaling, AmountIsLimited) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setupWallScaling();
	TestWallController dut;

	setArrayValues(config->wwBetaCltValues, 0.7f);
	engineConfiguration->wwAmountCold = 250;
	Sensor::setMockValue(SensorType::Clt, 0);

	// 0.7 * 2.5 would be more than all of the fuel
	EXPECT_NEAR(0.9f, dut.computeBeta(), 1e-4);
}

TEST(WallWettingScaling, BasicModelIsNotScaled) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setupWallScaling();
	TestWallController dut;

	engineConfiguration->complexWallModel = false;
	engineConfiguration->wwaeTau = 0.3f;
	engineConfiguration->wwaeBeta = 0.25f;
	engineConfiguration->wwAmountWarm = 200;
	engineConfiguration->wwDurationWarm = 200;
	Sensor::setMockValue(SensorType::Clt, 90);

	EXPECT_FLOAT_EQ(0.3f, dut.computeTau());
	EXPECT_FLOAT_EQ(0.25f, dut.computeBeta());
}
