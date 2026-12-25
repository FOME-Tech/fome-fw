#include "pch.h"

#include "trigger_scope.h"

static constexpr int timeoutUs = TriggerScopeSession::timeoutSeconds * 1e6f;

TEST(TriggerScope, SuspendsKnockOnlyWhileRunning) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	TriggerScopeSession dut;

	EXPECT_FALSE(dut.isActive());

	dut.start();
	EXPECT_TRUE(dut.isActive());

	dut.stop();
	EXPECT_FALSE(dut.isActive());

	// Activity alone doesn't start it, for example a late read after it was stopped
	dut.onActivity();
	EXPECT_FALSE(dut.isActive());
}

TEST(TriggerScope, KnockResumesIfUserGoesAway) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	TriggerScopeSession dut;

	dut.start();

	// Stays active for as long as data is being read
	for (size_t i = 0; i < 10; i++) {
		advanceTimeUs(0.9f * timeoutUs);
		EXPECT_TRUE(dut.isActive());
		dut.onActivity();
	}

	// Unplugged without stopping it
	advanceTimeUs(1.1f * timeoutUs);
	EXPECT_FALSE(dut.isActive());

	// Came back
	dut.onActivity();
	EXPECT_TRUE(dut.isActive());
}
