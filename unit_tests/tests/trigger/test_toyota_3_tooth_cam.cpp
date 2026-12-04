#include "pch.h"
#include "logicdata_csv_reader.h"

TEST(Toyota3ToothCam, RealEngineRunning) {
	CsvReader reader(1, /* vvtCount */ 1);

	reader.open("tests/trigger/resources/toyota_3_tooth_cam.csv");
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->isFasterEngineSpinUpEnabled = true;

	engineConfiguration->vvtMode[0] = VVT_TOYOTA_3_TOOTH;
	engineConfiguration->vvtOffsets[0] = 152.58;

	engineConfiguration->trigger.customTotalToothCount = 36;
	engineConfiguration->trigger.customSkippedToothCount = 2;
	eth.setTriggerType(trigger_type_e::TT_TOOTHED_WHEEL);

	bool hasSeenFirstVvt = false;

	while (reader.haveMore()) {
		reader.processLine(&eth);
		auto vvt1 = engine->triggerCentral.getVVTPosition(/*bankIndex*/ 0, /*camIndex*/ 0);

		if (vvt1) {
			if (!hasSeenFirstVvt) {
				EXPECT_NEAR(vvt1.Value, 0, /*precision*/ 1);
				hasSeenFirstVvt = true;
			}

			// cam position should never be reported outside of correct range
			EXPECT_TRUE(vvt1.Value > -3 && vvt1.Value < 3);
		}
	}

	EXPECT_EQ(getTriggerCentral()->triggerState.m_camResyncCounter, 0);

	EXPECT_NEAR(engine->triggerCentral.getVVTPosition(/*bankIndex*/ 0, /*camIndex*/ 0).value_or(0), 0, 1);
	ASSERT_EQ(3078, round(Sensor::getOrZero(SensorType::Rpm)));

	// TODO: why warnings?
	ASSERT_EQ(1, eth.recentWarnings()->getCount());
	ASSERT_EQ(ObdCode::CUSTOM_PRIMARY_TOO_MANY_TEETH, eth.recentWarnings()->get(0).Code);
}

static void test3tooth(size_t revsBeforeVvt, size_t teethBeforeVvt, bool expectSync, int expectCamResyncCounter) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->vvtMode[0] = VVT_TOYOTA_3_TOOTH;
	engineConfiguration->skippedWheelOnCam = false;
	engineConfiguration->trigger.customTotalToothCount = 12;
	engineConfiguration->trigger.customSkippedToothCount = 1;
	eth.setTriggerType(trigger_type_e::TT_TOOTHED_WHEEL);

	engineConfiguration->vvtOffsets[0] = 35;

	ASSERT_EQ(0, round(Sensor::getOrZero(SensorType::Rpm)));

	// Get the crank sync'd
	for (int i = 0; i < 4; i++) {
		eth.fireFall(1);
		eth.fireRise(9);
	}

	ASSERT_EQ(0, round(Sensor::getOrZero(SensorType::Rpm)));

	// skipped tooth - should sync here
	eth.fireFall(1);
	eth.fireRise(19);

	ASSERT_EQ(500, round(Sensor::getOrZero(SensorType::Rpm)));

	// We should be at TDC
	ASSERT_EQ(0, getTriggerCentral()->currentEngineDecodedPhase);

	// Do some number of revolutions before firing the cam tooth
	for (size_t i = 0; i < revsBeforeVvt; i++) {
		for (size_t j = 0; i < 10; i++) {
			eth.fireFall(1);
			eth.fireRise(9);
		}

		eth.fireFall(1);
		eth.fireRise(19);
	}

	// Bump ahead by some more teeth
	for (size_t i = 0; i < teethBeforeVvt; i++) {
		eth.fireFall(1);
		eth.fireRise(9);
	}
	auto expectedPhase = 360 * revsBeforeVvt + 30 * teethBeforeVvt;
	ASSERT_EQ(expectedPhase, getTriggerCentral()->currentEngineDecodedPhase);

	// No full sync yet, no VVT has arrived
	EXPECT_EQ(false, getTriggerCentral()->triggerState.hasSynchronizedPhase());

	// Now fire a cam tooth - this shouldn't change engine phase,
	// should set VVT position
	hwHandleVvtCamSignal(true, getTimeNowNt(), 0);

	EXPECT_EQ(expectCamResyncCounter, getTriggerCentral()->triggerState.m_camResyncCounter);
	EXPECT_EQ(expectSync, getTriggerCentral()->triggerState.hasSynchronizedPhase());

	if (expectSync) {
		EXPECT_EQ(5, getTriggerCentral()->getVVTPosition(0, 0).value_or(0));

		// Bump ahead by one tooth
		eth.fireFall(1);
		eth.fireRise(9);
		ASSERT_EQ(60, getTriggerCentral()->currentEngineDecodedPhase);
	} else {
		EXPECT_EQ(0, getTriggerCentral()->getVVTPosition(0, 0).value_or(0));
	}
}

// The cam has 3 teeth, which could arrive at one of 6 possible crank phases.
// 0 revs or 1 revs
// +0, +120, or +240 deg
// Test all 6 cases!

TEST(Toyota3ToothCam, TestFirstToothInPhase) {
	test3tooth(0, 1, true, 0);
}

TEST(Toyota3ToothCam, TestFirstToothOutOfPhase) {
	test3tooth(1, 1, true, 1);
}

TEST(Toyota3ToothCam, TestSecondToothInPhase) {
	test3tooth(0, 5, false, 0);
}

TEST(Toyota3ToothCam, TestSecondToothOutOfPhase) {
	test3tooth(1, 5, false, 0);
}

TEST(Toyota3ToothCam, TestThirdToothInPhase) {
	test3tooth(0, 9, false, 0);
}

TEST(Toyota3ToothCam, TestThirdToothOutOfPhase) {
	test3tooth(1, 9, false, 0);
}

// Fires one cam tooth on the given cam that reads `reading` degrees, and returns the VVT position
// that cam reports afterwards, if any. The tooth must be accepted to sync, so no position means it
// was outside the plausibility window.
static expected<angle_t> fireToothReading(int camIndex, bool movesNegative, float reading) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->vvtMode[camIndex] = VVT_TOYOTA_3_TOOTH;
	engineConfiguration->engineSyncCam = camIndex;
	engineConfiguration->invertVvtControlIntake = camIndex == 0 && movesNegative;
	engineConfiguration->invertVvtControlExhaust = camIndex == 1 && movesNegative;
	engineConfiguration->skippedWheelOnCam = false;
	engineConfiguration->trigger.customTotalToothCount = 12;
	engineConfiguration->trigger.customSkippedToothCount = 1;
	eth.setTriggerType(trigger_type_e::TT_TOOTHED_WHEEL);

	// The cam tooth arrives at engine phase 30, so this offset gives the requested reading
	engineConfiguration->vvtOffsets[camIndex] = reading + 30;

	// Get the crank sync'd, then move one tooth past the sync point
	for (int i = 0; i < 4; i++) {
		eth.fireFall(1);
		eth.fireRise(9);
	}
	eth.fireFall(1);
	eth.fireRise(19);
	eth.fireFall(1);
	eth.fireRise(9);
	EXPECT_EQ(30, getTriggerCentral()->currentEngineDecodedPhase);

	hwHandleVvtCamSignal(true, getTimeNowNt(), camIndex);

	return getTriggerCentral()->getVVTPosition(0, camIndex);
}

static void expectAccepted(int camIndex, bool movesNegative, float reading) {
	auto pos = fireToothReading(camIndex, movesNegative, reading);
	ASSERT_TRUE(pos.Valid) << "reading " << reading;
	EXPECT_NEAR(reading, pos.Value, 0.1);
}

static void expectRejected(int camIndex, bool movesNegative, float reading) {
	EXPECT_FALSE(fireToothReading(camIndex, movesNegative, reading).Valid) << "reading " << reading;
}

// A cam that advances from rest: the window is -37 to +80
TEST(Toyota3ToothCam, WindowAdvancingCam) {
	for (int camIndex : {0, 1}) {
		expectAccepted(camIndex, false, 75);
		expectAccepted(camIndex, false, -30);
		expectRejected(camIndex, false, 85);
		expectRejected(camIndex, false, -40);
	}
}

// A cam with its control direction inverted (most exhaust cams) retards from rest: the window is
// mirrored to -80 to +37, so a cam retarded 40 degrees is still tracked
TEST(Toyota3ToothCam, WindowRetardingCam) {
	for (int camIndex : {0, 1}) {
		expectAccepted(camIndex, true, -40);
		expectAccepted(camIndex, true, -75);
		expectAccepted(camIndex, true, 30);
		expectRejected(camIndex, true, -85);
		expectRejected(camIndex, true, 40);
	}
}
