/*
 * @file test_bench_test.cpp
 *
 * Bench test buttons, run together with the code that normally controls the same output
 */

#include "pch.h"

#include "bench_test.h"
#include "malfunction_central.h"
#include "malfunction_indicator.h"

#include <functional>
#include <vector>

static std::function<void(uint32_t)> onSleep;

void chThdSleepMicroseconds(uint32_t us) {
	if (onSleep) {
		onSleep(us);
	}
}

void chThdSleepMilliseconds(uint32_t ms) {
	chThdSleepMicroseconds(1000 * ms);
}

namespace {
struct Transition {
	float timeMs;
	bool state;
};

class BenchTest : public ::testing::Test {
protected:
	EngineTestHelper eth{engine_type_e::TEST_ENGINE};

	void TearDown() override {
		onSleep = nullptr;
		clearWarnings();
	}

	// Runs the requested bench test, calling otherThreads after every sleep, like the ECU's other threads
	// running meanwhile. Returns each change of the pin, with the time since the start.
	std::vector<Transition> run(OutputPin& pin, std::function<void(float)> otherThreads) {
		std::vector<Transition> changes;
		bool last = pin.getLogicValue();
		efitimeus_t start = getTimeNowUs();

		auto check = [&] {
			if (pin.getLogicValue() != last) {
				last = pin.getLogicValue();
				changes.push_back({(getTimeNowUs() - start) / 1000.0f, last});
			}
		};

		onSleep = [&](uint32_t us) {
			// Limit the test, in case the bench test never ends
			ASSERT_LT(getTimeNowUs() - start, 60'000'000);

			eth.moveTimeForwardAndInvokeEventsUs(us);
			check();
			otherThreads((getTimeNowUs() - start) / 1000.0f);
			check();
		};

		runPendingBenchTest();
		check();
		onSleep = nullptr;

		return changes;
	}
};
} // namespace

TEST_F(BenchTest, checkEngineBlinks) {
	auto& pin = enginePins.checkEnginePin;

	// Stopped with no fault codes: the light is normally on
	clearWarnings();
	updateMalfunctionIndicator();
	ASSERT_TRUE(pin.getLogicValue());

	milBench();
	auto changes = run(pin, [](float) { updateMalfunctionIndicator(); });

	// Already on, so 16 blinks are 16 times off with 15 times on between them
	ASSERT_EQ(31u, changes.size());
	for (size_t i = 0; i < changes.size(); i++) {
		EXPECT_EQ(i % 2 == 1, changes[i].state) << i;
		EXPECT_NEAR(500 * (i + 1), changes[i].timeMs, 15) << i;
	}

	// Back to normal afterwards
	updateMalfunctionIndicator();
	EXPECT_TRUE(pin.getLogicValue());
}

TEST_F(BenchTest, acRelayStaysOn) {
	auto& pin = enginePins.acRelay;

	acRelayBench();
	auto changes = run(pin, [](float) { engine->module<AcController>()->onSlowCallback(); });

	ASSERT_EQ(2u, changes.size());
	EXPECT_TRUE(changes[0].state);
	EXPECT_NEAR(0, changes[0].timeMs, 15);
	EXPECT_FALSE(changes[1].state);
	EXPECT_NEAR(3000, changes[1].timeMs, 15);

	// Normal control has the relay again
	pin.setValue(true);
	engine->module<AcController>()->onSlowCallback();
	EXPECT_FALSE(pin.getLogicValue());
}

TEST_F(BenchTest, starterRunsFullTime) {
	starterRelayBench();
	auto changes = run(enginePins.starterControl, [](float) {});

	ASSERT_EQ(2u, changes.size());
	EXPECT_TRUE(changes[0].state);
	EXPECT_FALSE(changes[1].state);
	EXPECT_NEAR(6000, changes[1].timeMs, 15);
}

TEST_F(BenchTest, notWhileEngineRunning) {
	Sensor::setMockValue(SensorType::Rpm, 2000);
	engine->rpmCalculator.setRpmValue(2000);
	ASSERT_TRUE(engine->rpmCalculator.isRunning());

	starterRelayBench();
	EXPECT_EQ(0u, run(enginePins.starterControl, [](float) {}).size());

	acRelayBench();
	EXPECT_EQ(0u, run(enginePins.acRelay, [](float) {}).size());
}

TEST_F(BenchTest, starterReleasedWhenEngineStarts) {
	starterRelayBench();
	auto changes = run(enginePins.starterControl, [](float timeMs) {
		if (timeMs > 1000) {
			engine->rpmCalculator.setRpmValue(1000);
		}
	});

	ASSERT_EQ(2u, changes.size());
	EXPECT_FALSE(changes[1].state);
	EXPECT_NEAR(1000, changes[1].timeMs, 25);
}

TEST_F(BenchTest, abortEndsPulse) {
	starterRelayBench();
	auto changes = run(enginePins.starterControl, [](float timeMs) {
		if (timeMs > 1000) {
			cancelBenchTest();
		}
	});

	ASSERT_EQ(2u, changes.size());
	EXPECT_FALSE(changes[1].state);
	EXPECT_NEAR(1000, changes[1].timeMs, 25);

	// Nothing is left scheduled that could switch the starter later
	EXPECT_EQ(0, engine->scheduler.size());

	// An abort doesn't affect the next test
	starterRelayBench();
	EXPECT_EQ(2u, run(enginePins.starterControl, [](float) {}).size());
}

TEST_F(BenchTest, secondButtonWaitsForFirstTest) {
	bool pressed = false;
	starterRelayBench();
	auto changes = run(enginePins.starterControl, [&](float timeMs) {
		if (timeMs > 1000 && !pressed) {
			pressed = true;
			milBench();
		}
		// The running test keeps its own output
		EXPECT_TRUE(isBenchTesting(enginePins.starterControl));
	});

	ASSERT_EQ(2u, changes.size());
	EXPECT_NEAR(6000, changes[1].timeMs, 15);

	// Then the second one runs
	EXPECT_GT(run(enginePins.checkEnginePin, [](float) {}).size(), 30u);
}
