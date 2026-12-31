/**
 * @file	test_trigger_decoder.cpp
 *
 * Tests of the trigger decoder and of trigger shape definitions by themselves.
 *
 * Tests of a whole running engine (RPM, spark and injection outputs) live elsewhere and use the
 * simulated engine in harness/engine_sim.h: see test_engine_invariants.cpp,
 * ignition_injection/test_spark_outputs.cpp and ignition_injection/test_injection_outputs.cpp.
 */

#include "pch.h"

#include "trigger_decoder.h"
#include "trigger_chrysler.h"
#include "trigger_universal.h"

// Feed a decoder directly: a wheel that needs no sync point is synchronized by its first tooth,
// then just counts teeth around the revolution
TEST(trigger, decoderCountsTeethOfWheelWithoutSyncPoint) {
	EngineTestHelper eth(engine_type_e::FORD_INLINE_6_1995);

	TriggerDecoderBase state_("test");
	TriggerDecoderBase* sta = &state_;

	const auto& triggerConfiguration = engine->triggerCentral.primaryTriggerConfiguration;

	ASSERT_FALSE(sta->shaft_is_synchronized) << "shaft_is_synchronized";
	int r = 10;
	sta->decodeTriggerEvent(
			"t",
			engine->triggerCentral.triggerShape,
			/* override */ nullptr,
			triggerConfiguration,
			TriggerEvent::PrimaryRising,
			++r);
	ASSERT_TRUE(sta->shaft_is_synchronized); // first signal rise synchronize
	ASSERT_EQ(0, sta->getCurrentIndex());

	for (int i = 2; i < 10; i += 2) {
		sta->decodeTriggerEvent(
				"t",
				engine->triggerCentral.triggerShape,
				/* override */ nullptr,
				triggerConfiguration,
				TriggerEvent::PrimaryRising,
				r++);
		EXPECT_EQ(i, sta->getCurrentIndex());
	}

	sta->decodeTriggerEvent(
			"test",
			engine->triggerCentral.triggerShape,
			/* override */ nullptr,
			triggerConfiguration,
			TriggerEvent::PrimaryRising,
			r++);
	ASSERT_EQ(10, sta->getCurrentIndex());

	sta->decodeTriggerEvent(
			"test",
			engine->triggerCentral.triggerShape,
			/* override */ nullptr,
			triggerConfiguration,
			TriggerEvent::PrimaryRising,
			r++);
	ASSERT_EQ(0, sta->getCurrentIndex()); // new revolution
}

extern TriggerDecoderBase initState;

// The sync point of an engine type's trigger is where it's expected to be, and (optionally) the gap
// ratio the decoder measures there is what the trigger definition intends
static void expectSyncPoint(const char* msg, engine_type_e type, int synchPointIndex, float expectedGapRatio = NAN) {
	// Some configs use aux valves, which requires this sensor
	std::unordered_map<SensorType, float> sensorVals = {{SensorType::DriverThrottleIntent, 0}};
	EngineTestHelper eth(type, sensorVals);

	TriggerWaveform* t = &engine->triggerCentral.triggerShape;

	ASSERT_FALSE(t->shapeDefinitionError) << msg;

	ASSERT_EQ(synchPointIndex, t->getTriggerWaveformSynchPointIndex()) << msg;
	if (!std::isnan(expectedGapRatio)) {
		EXPECT_NEAR(expectedGapRatio, initState.triggerSyncGapRatio, 0.001) << msg;
	}
}

TEST(trigger, skippedToothWheelShape) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	TriggerWaveform* s = &engine->triggerCentral.triggerShape;

	// Two evenly spaced teeth: four edges, a quarter of the cycle apart
	initializeSkippedToothTrigger(s, 2, 0, FOUR_STROKE_CAM_SENSOR, SyncEdge::Rise);
	EXPECT_EQ(s->getSize(), 4);
	ASSERT_EQ(s->pattern.getSwitchTime(0), 0.25);
	ASSERT_EQ(s->pattern.getSwitchTime(1), 0.5);
	ASSERT_EQ(s->pattern.getSwitchTime(2), 0.75);
	ASSERT_EQ(s->pattern.getSwitchTime(3), 1);
}

TEST(trigger, syncPointsOfEngineTypes) {
	expectSyncPoint("Miata 2003", engine_type_e::FRANKENSO_MAZDA_MIATA_2003, 3);

	expectSyncPoint("Ford inline 6", engine_type_e::FORD_INLINE_6_1995, 0);

	expectSyncPoint("ford aspire", engine_type_e::FORD_ASPIRE_1996, 4);

	expectSyncPoint("Miata NB2", engine_type_e::HELLEN_NB2, 3);

	expectSyncPoint("test 2/1 both", engine_type_e::TEST_ISSUE_366_BOTH, 0);
	expectSyncPoint("test 2/1 rise", engine_type_e::TEST_ISSUE_366_RISE, 0);

	expectSyncPoint("test engine", engine_type_e::TEST_ENGINE, 0);

	expectSyncPoint("test1+1", engine_type_e::DEFAULT_FRANKENSO, 0);

	expectSyncPoint("CAMARO_4", engine_type_e::CAMARO_4, 40);

	expectSyncPoint("vw ABA", engine_type_e::VW_ABA, 0);
}

// Teeth are in degrees of the wheel, so the same wheel is described the same way wherever it's mounted
TEST(trigger, toothedWheelOnCrankOrCam) {
	for (auto mode : {FOUR_STROKE_CRANK_SENSOR, FOUR_STROKE_CAM_SENSOR}) {
		PrimaryTriggerWaveform shape;
		shape.initialize(mode, SyncEdge::RiseOnly);
		shape.addTooth(45, 10);
		shape.addToothedWheel(4, {0, 2}, 0.25f);

		// Slots 1 and 3 have teeth, which end where their slot does
		float expected[] = {35, 45, 157.5f, 180, 337.5f, 360};
		ASSERT_EQ(efi::size(expected), shape.getSize());
		for (size_t i = 0; i < efi::size(expected); i++) {
			EXPECT_FLOAT_EQ(expected[i] / 360, shape.pattern.getSwitchTime(i)) << i;
			EXPECT_EQ(i % 2 == 0, shape.pattern.getChannelState(0, i)) << i;
		}
		EXPECT_FALSE(shape.shapeDefinitionError);
	}
}

// A wheel that repeats is described as the whole wheel, but only the first repeat is stored
TEST(trigger, toothedWheelThatRepeats) {
	PrimaryTriggerWaveform shape;
	shape.initialize(FOUR_STROKE_SYMMETRICAL_CRANK_SENSOR, SyncEdge::RiseOnly);
	shape.addToothedWheel(36, {0, 1});

	// 18 slots in half a turn, two of them empty
	ASSERT_EQ(16u * 2, shape.getSize());
	EXPECT_FLOAT_EQ(25.0f / 180, shape.pattern.getSwitchTime(0));
	EXPECT_FLOAT_EQ(30.0f / 180, shape.pattern.getSwitchTime(1));
	// Has to be exact, or the shape is rejected
	EXPECT_EQ(1, shape.pattern.getSwitchTime(31));
}

// Edges that are out of order make the shape invalid, and aren't added to it
TEST(trigger, edgesHaveToBeInOrder) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// Before the last edge, at the same angle, and at the same angle but for a rounding error
	for (float angle : {90.0f, 180.0f, 180.01f}) {
		PrimaryTriggerWaveform shape;
		shape.initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::Rise);
		shape.addEvent720(100, true);
		shape.addEvent720(180, false);
		ASSERT_FALSE(shape.shapeDefinitionError);

		shape.addEvent720(angle, true);
		EXPECT_TRUE(shape.shapeDefinitionError) << angle;
		EXPECT_EQ(2u, shape.getSize()) << angle;
	}
}

// Each edge changes one channel, and leaves the other as it was
TEST(trigger, edgesKeepOtherChannelLevel) {
	PrimaryTriggerWaveform shape;
	shape.initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::Rise);
	// Left over from a pattern that was there before, which happens as shapes are rebuilt in place
	shape.addEvent720(100, true, TriggerWheel::T_SECONDARY);
	shape.initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::Rise);

	shape.addEvent720(100, true, TriggerWheel::T_PRIMARY);
	shape.addEvent720(200, true, TriggerWheel::T_SECONDARY);
	shape.addEvent720(300, false, TriggerWheel::T_PRIMARY);
	shape.addEvent720(720, false, TriggerWheel::T_SECONDARY);

	bool primary[] = {true, true, false, false};
	bool secondary[] = {false, true, true, false};
	bool isRise[] = {true, true, false, false};
	ASSERT_EQ(efi::size(primary), shape.getSize());
	for (size_t i = 0; i < efi::size(primary); i++) {
		EXPECT_EQ(primary[i], shape.pattern.getChannelState(0, i)) << i;
		EXPECT_EQ(secondary[i], shape.pattern.getChannelState(1, i)) << i;
		EXPECT_EQ(isRise[i], shape.pattern.isRise(i)) << i;
	}
}
