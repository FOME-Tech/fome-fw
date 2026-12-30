/*
 * test_startOfCrankingPrimingPulse.cpp
 *
 *  Created on: Mar 4, 2018
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

TEST(engine, testPlainCrankingWithoutAdvancedFeatures) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	setTable(config->injectionPhase, -180.0f);
	engineConfiguration->isFasterEngineSpinUpEnabled = false;
	engine->tdcMarkEnabled = false;
	engineConfiguration->cranking.baseFuel = 12;

	setupSimpleTestEngineWithMafAndTT_ONE_trigger(&eth);
	ASSERT_EQ(0, Sensor::getOrZero(SensorType::Rpm)) << "RPM=0";

	eth.fireTriggerEventsWithDuration(/* durationMs */ 200);
	// still no RPM since need to cycles measure cycle duration
	ASSERT_EQ(0, Sensor::getOrZero(SensorType::Rpm)) << "start-RPM#1";

	eth.fireRise(/* delayMs */ 200);
	ASSERT_EQ(300, Sensor::getOrZero(SensorType::Rpm)) << "RPM#2";
	// two simultaneous injections
	ASSERT_EQ(4, engine->scheduler.size()) << "plain#2";

	eth.assertEvent5("sim start", 0, (void*)startInjection, 100000 - 1625);
	// -1 because ugh floating point math
	eth.assertEvent5("sim end", 1, (void*)endInjection, 100000 - 1);
}

TEST(priming, startScheduling) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	ASSERT_EQ(0, Sensor::getOrZero(SensorType::Rpm)) << "RPM=0";

	// Turn on the ignition switch!
	engine->module<PrimeController>()->onIgnitionStateChanged(true);

	ASSERT_EQ(1, engine->scheduler.size()) << "prime fuel";
}

TEST(priming, duration) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	MockInjectorModel2 injectorModel;
	engine->module<InjectorModelPrimary>().set(&injectorModel);

	for (size_t i = 0; i < efi::size(engineConfiguration->primeBins); i++) {
		engineConfiguration->primeBins[i] = i * 10;
	}

	EXPECT_CALL(injectorModel, getInjectionDuration(0.075f)).WillOnce(Return(20.0f));
	engineConfiguration->primeValues[5] = 75; // <-- We test this point

	// With coolant temp, we should see value from mock
	Sensor::setMockValue(SensorType::Clt, 50);
	EXPECT_EQ(20, engine->module<PrimeController>()->getPrimeDuration());

	// Without coolant temp, no prime
	Sensor::resetMockValue(SensorType::Clt);
	EXPECT_EQ(0, engine->module<PrimeController>()->getPrimeDuration());
}

// Holding the pedal down at key-on selects flood clear, which skips the prime. This goes by the pedal,
// not the throttle, the same as the flood clear fuel cut.
TEST(priming, skippedForFloodClearByPedal) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->isCylinderCleanupEnabled = true;

	Sensor::setMockValue(SensorType::Tps1, 0);
	Sensor::setMockValue(SensorType::DriverThrottleIntent, 95);

	engine->module<PrimeController>()->onIgnitionStateChanged(true);
	EXPECT_EQ(0, engine->scheduler.size());
}

TEST(priming, notSkippedForOpenThrottleWithPedalUp) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->isCylinderCleanupEnabled = true;

	Sensor::setMockValue(SensorType::Tps1, 95);
	Sensor::setMockValue(SensorType::DriverThrottleIntent, 0);

	engine->module<PrimeController>()->onIgnitionStateChanged(true);
	EXPECT_EQ(1, engine->scheduler.size());
}

// Turning injection off is how you keep fuel out of the engine, so it has to stop the prime too
TEST(priming, skippedWithInjectionDisabled) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->isInjectionEnabled = false;

	engine->module<PrimeController>()->onIgnitionStateChanged(true);
	EXPECT_EQ(0, engine->scheduler.size());
}

static void setupPrimeTest(MockInjectorModel2& injectorModel) {
	engine->module<InjectorModelPrimary>().set(&injectorModel);
	EXPECT_CALL(injectorModel, getInjectionDuration(::testing::_)).WillRepeatedly(Return(20.0f));

	Sensor::setMockValue(SensorType::Clt, 20);

	// 0.5s configured + 100ms minimum = 600ms total delay
	engineConfiguration->primingDelay = 0.5f;
}

TEST(priming, firesAfterDelay) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	MockInjectorModel2 injectorModel;
	setupPrimeTest(injectorModel);

	auto prime = engine->module<PrimeController>();

	prime->onIgnitionStateChanged(true);
	ASSERT_EQ(1, engine->scheduler.size());

	// Not yet time to prime
	eth.moveTimeForwardMs(590);
	EXPECT_EQ(0, eth.executeActions());
	EXPECT_FALSE(prime->isPriming());

	// Delay elapsed, injectors open
	eth.moveTimeForwardMs(20);
	EXPECT_EQ(1, eth.executeActions());
	EXPECT_TRUE(prime->isPriming());
	for (size_t i = 0; i < engine->engineState.cylinderCount; i++) {
		EXPECT_TRUE(enginePins.injectors[i].getLogicValue()) << i;
	}

	// Pulse ends after 20ms
	eth.moveTimeForwardMs(25);
	EXPECT_EQ(1, eth.executeActions());
	EXPECT_FALSE(prime->isPriming());
	for (size_t i = 0; i < engine->engineState.cylinderCount; i++) {
		EXPECT_FALSE(enginePins.injectors[i].getLogicValue()) << i;
	}
}

TEST(priming, cancelledIfIgnitionOffDuringDelay) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	MockInjectorModel2 injectorModel;
	setupPrimeTest(injectorModel);

	auto prime = engine->module<PrimeController>();

	prime->onIgnitionStateChanged(true);
	ASSERT_EQ(1, engine->scheduler.size());

	// Key turned back off before the prime fires
	eth.moveTimeForwardMs(300);
	prime->onIgnitionStateChanged(false);

	// The scheduled prime start runs, but must not open the injectors
	eth.moveTimeForwardMs(500);
	EXPECT_EQ(1, eth.executeActions());
	EXPECT_FALSE(prime->isPriming());
	EXPECT_EQ(0, engine->scheduler.size());
	for (size_t i = 0; i < engine->engineState.cylinderCount; i++) {
		EXPECT_FALSE(enginePins.injectors[i].getLogicValue()) << i;
	}
}

static void doNothing(void*) {}

// The end of the priming pulse is scheduled from the callback that starts it, which has just given its
// own timer slot back to the pool, so the end always gets a slot even when every other one is taken.
TEST(priming, endsEvenWhenSchedulerIsFull) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	MockInjectorModel2 injectorModel;
	setupPrimeTest(injectorModel);

	auto prime = engine->module<PrimeController>();

	prime->onIgnitionStateChanged(true);
	ASSERT_EQ(1, engine->scheduler.size());

	// Try to take more slots than there are, for longer than the test runs
	for (int i = 0; i < 100; i++) {
		engine->scheduler.schedule("test", nullptr, getTimeNowNt() + MS2NT(5000), {doNothing});
	}
	ASSERT_EQ(64, engine->scheduler.size()) << "pool should be full";

	eth.moveTimeForwardMs(610);
	eth.executeActions();
	EXPECT_TRUE(prime->isPriming());

	eth.moveTimeForwardMs(25);
	eth.executeActions();
	EXPECT_FALSE(prime->isPriming());
	for (size_t i = 0; i < engine->engineState.cylinderCount; i++) {
		EXPECT_FALSE(enginePins.injectors[i].getLogicValue()) << i;
	}
}
