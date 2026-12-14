#include "pch.h"

struct MockLambdaMonitor : public LambdaMonitorBase {
	bool isGood = true;
	bool isCurrentlyGood(float /*rpm*/, float /*load*/) const override {
		return isGood;
	}

	bool isRestore = false;
	bool restoreConditionsMet(float /*rpm*/, float /*load*/) const override {
		return isRestore;
	}

	float getTimeout() const override {
		// Timeout of 1 second
		return 1;
	}

	MOCK_METHOD(float, getMaxAllowedLambda, (float rpm, float load), (const, override));
};

TEST(LambdaMonitor, Response) {
	MockLambdaMonitor mlm;

	int startTime = 1e6;
	setTimeNowUs(startTime);

	mlm.isGood = true;
	mlm.isRestore = false;
	mlm.update(2000, 50);
	EXPECT_TRUE(mlm.lambdaCurrentlyGood);
	EXPECT_FALSE(mlm.isCut());

	// now lambda will be bad, but we don't cut yet
	mlm.isGood = false;
	mlm.update(2000, 50);
	EXPECT_FALSE(mlm.lambdaCurrentlyGood);
	EXPECT_FALSE(mlm.isCut());

	// 0.9 second later, still not cut
	setTimeNowUs(startTime + 0.9e6);
	mlm.update(2000, 50);
	EXPECT_FALSE(mlm.lambdaCurrentlyGood);
	EXPECT_FALSE(mlm.isCut());

	// 1.1 second later, cut!
	setTimeNowUs(startTime + 1.1e6);
	mlm.update(2000, 50);
	EXPECT_FALSE(mlm.lambdaCurrentlyGood);
	EXPECT_TRUE(mlm.isCut());

	// Lambda goes back to normal, but restore conditions not met so we should stay cut
	mlm.isGood = true;
	mlm.update(2000, 50);
	EXPECT_TRUE(mlm.lambdaCurrentlyGood);
	EXPECT_TRUE(mlm.isCut());

	mlm.isRestore = true;
	mlm.update(2000, 50);
	EXPECT_TRUE(mlm.lambdaCurrentlyGood);
	EXPECT_FALSE(mlm.isCut());
}

struct ZeroTimeoutLambdaMonitor : public MockLambdaMonitor {
	float getTimeout() const override {
		// On a real ECU some time always passes between resetting the timer and checking it
		advanceTimeUs(10);
		return 0;
	}
};

TEST(LambdaMonitor, ZeroTimeout) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	ZeroTimeoutLambdaMonitor mlm;

	// Good lambda must never cut
	mlm.isGood = true;
	mlm.update(2000, 50);
	EXPECT_FALSE(mlm.isCut());

	// Bad lambda cuts without any delay
	mlm.isGood = false;
	mlm.update(2000, 50);
	EXPECT_TRUE(mlm.isCut());
}

// The restore conditions may be impossible to meet while stopped or cranking (MAP is near atmospheric),
// so a stall has to clear the cut or the engine can't be restarted.
TEST(LambdaMonitor, EngineStopClearsCut) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->lambdaProtectionEnable = true;
	engineConfiguration->lambdaProtectionMinRpm = 1000;
	engineConfiguration->lambdaProtectionMinLoad = 50;
	engineConfiguration->lambdaProtectionMinTps = 50;
	engineConfiguration->lambdaProtectionTimeout = 0.5f;
	engineConfiguration->lambdaProtectionRestoreLoad = 30;
	setTable(config->lambdaMaxDeviationTable, 0.1f);
	engine->fuelComputer.targetLambda = 0.85f;

	Sensor::setMockValue(SensorType::Tps1, 100);
	Sensor::setMockValue(SensorType::Lambda1, 1.2f);
	engine->rpmCalculator.setRpmValue(3000);
	advanceTimeUs(10e6);

	// Lean under load for longer than the timeout
	auto& dut = engine->lambdaMonitor;
	dut.update(3000, 100);
	advanceTimeUs(1e6);
	dut.update(3000, 100);
	ASSERT_TRUE(dut.isCut());

	// Load never falls, so the cut holds as the engine slows down
	Sensor::setMockValue(SensorType::Tps1, 0);
	dut.update(200, 100);
	ASSERT_TRUE(dut.isCut());

	// Losing trigger sync while still turning isn't a stop, and must not give fuel back
	eth.fireTriggerEvents2(/*count*/ 4, /*delayMs*/ 5);
	engine->OnTriggerSynchronizationLost();
	ASSERT_TRUE(engine->triggerCentral.engineMovedRecently());
	engine->periodicSlowCallback();
	ASSERT_TRUE(dut.isCut());

	// No trigger events for a long time: the engine has stopped
	advanceTimeUs(10e6);
	engine->periodicSlowCallback();
	EXPECT_FALSE(dut.isCut());

	// And it stays clear while cranking
	dut.update(200, 100);
	EXPECT_FALSE(dut.isCut());
}
