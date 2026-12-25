#include "pch.h"

#include "option_byte_repair.h"

using namespace option_byte_repair;

// Some unrelated OPTCR bits that are normally set (RDP level 0, BOR off, no write protection),
// to check they never count as bad
static constexpr uint32_t healthyOptcr = 0x0FFFAAEC;

TEST(OptionByteRepair, HealthyChipIsLeftAlone) {
	EXPECT_EQ(Action::None, decide(healthyOptcr, 1024, false));
	EXPECT_EQ(Action::None, decide(healthyOptcr, 2048, false));
	EXPECT_EQ(Action::None, decide(healthyOptcr, 1024, true));
}

TEST(OptionByteRepair, Db1mOnlyMattersOn1MbParts) {
	EXPECT_EQ(Action::Repair, decide(healthyOptcr | Db1m, 1024, false));

	// A 2 MB part is always dual-bank: DB1M means nothing there
	EXPECT_EQ(Action::None, decide(healthyOptcr | Db1m, 2048, false));
	EXPECT_EQ(Action::None, decide(healthyOptcr | Db1m, 512, false));
}

TEST(OptionByteRepair, Bfb2IsRepairedOnAnySize) {
	EXPECT_EQ(Action::Repair, decide(healthyOptcr | Bfb2, 1024, false));
	EXPECT_EQ(Action::Repair, decide(healthyOptcr | Bfb2, 2048, false));
	EXPECT_EQ(Action::Repair, decide(healthyOptcr | Bfb2 | Db1m, 1024, false));
}

// If the bits don't clear, the boot after the repair's own reset must not try again,
// or the ECU would reset and rewrite its option bytes forever
TEST(OptionByteRepair, OnlyOneAttemptPerPowerUp) {
	EXPECT_EQ(Action::GiveUp, decide(healthyOptcr | Db1m, 1024, true));
	EXPECT_EQ(Action::GiveUp, decide(healthyOptcr | Bfb2, 2048, true));
}
