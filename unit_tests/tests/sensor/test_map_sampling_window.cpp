#include "pch.h"

// The default sampling window should watch each cylinder breathe in, so that its reading belongs to that cylinder
TEST(MapSamplingWindow, DefaultIsInsideOwnIntakeStroke) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	for (auto firingOrder : {FO_1, FO_1_3_2, FO_1_3_4_2, FO_1_2_4_5_3}) {
		engineConfiguration->firingOrder = firingOrder;
		prepareOutputSignals();

		for (float rpm : {500, 800, 3000, 7000, 9000}) {
			Sensor::setMockValue(SensorType::Rpm, rpm);
			engine->module<MapAveragingModule>()->onFastCallback();

			for (size_t i = 0; i < engine->engineState.cylinderCount; i++) {
				// Relative to this cylinder's firing TDC. Intake runs from 360 to 540 degrees.
				float start = engine->engineState.mapAveragingStart[i] - engine->cylinders[i].getAngleOffset();
				wrapAngle(start, "test", ObdCode::CUSTOM_ERR_6562);
				float end = start + engine->engineState.mapAveragingDuration;

				EXPECT_GE(start, 360) << "firing order " << firingOrder << " cylinder " << i << " rpm " << rpm;
				EXPECT_LE(end, 540) << "firing order " << firingOrder << " cylinder " << i << " rpm " << rpm;
			}
		}
	}
}

namespace {
// Reads volts straight through as pressure
struct PassThrough : public SensorConverter {
	SensorResult convert(float input) const override {
		return input;
	}
};

struct TestAverager {
	PassThrough converter;
	MapAverager averager{SensorType::MapFast, MS2NT(200)};

	TestAverager() {
		averager.setFunction(converter);
	}

	// One sampling window, starting now
	void window(float map, int durationUs) {
		averager.start(0);
		averager.submit(map);
		advanceTimeUs(durationUs);
		averager.stop();
	}
};
} // namespace

TEST(MapSampleTime, IsTheMiddleOfTheWindow) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	TestAverager dut;

	advanceTimeUs(10'000);
	dut.window(50, 4000);
	EXPECT_EQ(dut.averager.getSampleTime(), US2NT(12'000));

	// It belongs to the reading, so it stays put until there's a new one
	advanceTimeUs(20'000);
	EXPECT_EQ(dut.averager.getSampleTime(), US2NT(12'000));

	dut.window(50, 1000);
	EXPECT_EQ(dut.averager.getSampleTime(), US2NT(34'500));
}

TEST(MapSampleTime, FollowsTheRunningMinimum) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE, [](engine_configuration_s* cfg) { cfg->mapMinBufferLength = 3; });
	TestAverager dut;
	auto map = [&] { return dut.averager.get().value_or(-1); };

	// Windows are 10 ms long, so their middles are at 5, 15, 25 ms and so on
	setTimeNowUs(0);
	dut.window(30, 10'000);
	EXPECT_FLOAT_EQ(map(), 30);
	EXPECT_EQ(dut.averager.getSampleTime(), US2NT(5'000));

	// Tip-in: the lowest reading is the oldest one
	dut.window(40, 10'000);
	dut.window(50, 10'000);
	EXPECT_FLOAT_EQ(map(), 30);
	EXPECT_EQ(dut.averager.getSampleTime(), US2NT(5'000));

	// Until it drops out of the buffer
	dut.window(60, 10'000);
	EXPECT_FLOAT_EQ(map(), 40);
	EXPECT_EQ(dut.averager.getSampleTime(), US2NT(15'000));

	// Tip-out: the lowest reading is the newest one
	dut.window(20, 10'000);
	EXPECT_FLOAT_EQ(map(), 20);
	EXPECT_EQ(dut.averager.getSampleTime(), US2NT(45'000));
}
