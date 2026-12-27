/**
 * @file test_engine_presets.cpp
 */

#include "pch.h"

// An NB1 with the 36-1 crank wheel: everything from the NB1 preset, with only the crank trigger changed.
// It must not get the NB2's gearbox, compression ratio or VVT.
TEST(enginePresets, hellenNb1With36ToothWheel) {
	EngineTestHelper eth(engine_type_e::HELLEN_NB1_36);

	EXPECT_EQ(engine_type_e::HELLEN_NB1_36, engineConfiguration->engineType);

	EXPECT_EQ(trigger_type_e::TT_TOOTHED_WHEEL_36_1, engineConfiguration->trigger.type);
	EXPECT_FLOAT_EQ(76, engineConfiguration->globalTriggerAngleOffset);
	EXPECT_EQ(VVT_MIATA_NB, engineConfiguration->vvtMode[0]);

	EXPECT_STREQ("NB1", engineConfiguration->engineCode);
	EXPECT_FLOAT_EQ(9.5, engineConfiguration->compressionRatio);
	EXPECT_EQ(5, engineConfiguration->totalGearsCount);
	EXPECT_FLOAT_EQ(256, engineConfiguration->injector.flow);
}
