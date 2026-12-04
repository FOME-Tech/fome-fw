#include "pch.h"

#include "map_cylinder_balance.h"

// Sampling order of a 4 cylinder engine, as cylinder indices
static const uint8_t samplingOrder[] = {0, 2, 3, 1};

// Feed whole cycles of windows: MAP starts at map and rises by rise per window
static void feedCycles(MapCylinderBalance& balance, int cycles, float map, float rise, const float (&offsets)[4]) {
	for (int c = 0; c < cycles; c++) {
		for (auto cyl : samplingOrder) {
			balance.onSample(map + offsets[cyl], cyl, 4);
			map += rise;
		}
	}
}

TEST(MapCylinderBalance, LearnsSteadyOffsets) {
	MapCylinderBalance balance;

	feedCycles(balance, 20, 80, 0, {3, -1, 0, -2});

	EXPECT_NEAR(3, balance.getOffset(0), 0.01);
	EXPECT_NEAR(-1, balance.getOffset(1), 0.01);
	EXPECT_NEAR(0, balance.getOffset(2), 0.01);
	EXPECT_NEAR(-2, balance.getOffset(3), 0.01);
}

TEST(MapCylinderBalance, OffsetsAreRelativeToTheAverage) {
	MapCylinderBalance balance;

	// All cylinders read 2 high: nothing to balance, it's a shift of the whole manifold
	feedCycles(balance, 20, 80, 0, {5, 1, 2, 0});

	EXPECT_NEAR(3, balance.getOffset(0), 0.01);
	EXPECT_NEAR(-1, balance.getOffset(1), 0.01);
	EXPECT_NEAR(0, balance.getOffset(2), 0.01);
	EXPECT_NEAR(-2, balance.getOffset(3), 0.01);
}

TEST(MapCylinderBalance, RampIsNotAnOffset) {
	MapCylinderBalance balance;

	// Throttle opening: each cylinder's latest window was taken at a different point on the ramp
	feedCycles(balance, 5, 30, 4, {0, 0, 0, 0});

	for (uint8_t cyl = 0; cyl < 4; cyl++) {
		EXPECT_NEAR(0, balance.getOffset(cyl), 1e-4);
	}
}

TEST(MapCylinderBalance, LearnsOffsetsDuringRamp) {
	MapCylinderBalance balance;

	// A slow rise in MAP during a pull doesn't stop the offsets being learned
	feedCycles(balance, 20, 60, 0.5, {3, -1, 0, -2});

	EXPECT_NEAR(3, balance.getOffset(0), 0.01);
	EXPECT_NEAR(-1, balance.getOffset(1), 0.01);
	EXPECT_NEAR(0, balance.getOffset(2), 0.01);
	EXPECT_NEAR(-2, balance.getOffset(3), 0.01);
}

TEST(MapCylinderBalance, FollowsChangingOffsets) {
	MapCylinderBalance balance;

	feedCycles(balance, 20, 100, 0, {3, -1, 0, -2});

	// A standing wave moves with RPM: a few cycles later the offsets have followed it
	feedCycles(balance, 6, 100, 0, {-2, 2, 1, -1});

	EXPECT_NEAR(-2, balance.getOffset(0), 0.2);
	EXPECT_NEAR(2, balance.getOffset(1), 0.2);
	EXPECT_NEAR(1, balance.getOffset(2), 0.2);
	EXPECT_NEAR(-1, balance.getOffset(3), 0.2);
}

TEST(MapCylinderBalance, NoLearningWithoutEveryCylinder) {
	MapCylinderBalance balance;

	// Only one cylinder sampled: there's nothing to compare it with
	for (int i = 0; i < 20; i++) {
		balance.onSample(80 + i, 0, 4);
	}

	EXPECT_EQ(0, balance.getOffset(0));

	// A skipped window breaks the cycle: the windows on either side of the gap don't learn
	balance.onSample(80, 0, 4);
	balance.onSample(80, 2, 4);
	balance.onSample(80, 3, 4);
	balance.onSample(80, 1, 4);
	balance.onSample(80, 0, 4);
	// cylinder 2's window missing
	balance.onSample(110, 3, 4);
	balance.onSample(80, 1, 4);

	for (uint8_t cyl = 0; cyl < 4; cyl++) {
		EXPECT_EQ(0, balance.getOffset(cyl));
	}
}

TEST(MapCylinderBalance, LoggedThrottleBlipDoesNotReadAboveAtmosphere) {
	MapCylinderBalance balance;

	// Idle before the blip
	feedCycles(balance, 10, 30, 0, {0, 0, 0, 0});

	// Window averages from a throttle blip on a 2.5L 4 cylinder, baro 99 kPa, in the order they
	// were taken. Balancing from each cylinder's latest window read as much as 116 kPa here.
	const float blip[] = {37, 42, 49, 58, 71, 85, 95, 97, 98, 98, 99, 98, 98, 97, 97, 97};

	for (size_t i = 0; i < efi::size(blip); i++) {
		uint8_t cyl = samplingOrder[i % efi::size(samplingOrder)];

		// Same order as MapAverager::onSample: correct with what was learned before this window
		float corrected = blip[i] - balance.getOffset(cyl);
		balance.onSample(blip[i], cyl, 4);

		EXPECT_LT(corrected, 101) << "window " << i << ", cylinder " << (int)cyl;
	}
}

TEST(MapCylinderBalance, OddCylinderCountDuringRamp) {
	MapCylinderBalance balance;

	const uint8_t order[] = {0, 1, 4, 2, 3};
	const float offsets[] = {2, -1, 0, 1, -2};

	float map = 40;
	for (int c = 0; c < 20; c++) {
		for (auto cyl : order) {
			balance.onSample(map + offsets[cyl], cyl, 5);
			map += 0.5;
		}
	}

	for (uint8_t cyl = 0; cyl < 5; cyl++) {
		EXPECT_NEAR(offsets[cyl], balance.getOffset(cyl), 0.01);
	}
}
