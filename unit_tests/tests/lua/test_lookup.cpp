#include "pch.h"
#include "value_lookup.h"

TEST(LuaBasic, configLookup) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	{
		const char* name = "ignitionDwellForCrankingMs";
		setConfigValueByName(name, 1.6);
		ASSERT_NEAR(1.6, getConfigValueByName(name).value_or(-1), EPS3D);
	}

	{
		const char* name = "launchRpm";
		engineConfiguration->launchRpm = 100;
		ASSERT_EQ(100.0, getConfigValueByName(name).value_or(-1));
		setConfigValueByName(name, 160);
		ASSERT_EQ(160.0, getConfigValueByName(name).value_or(-1));
	}

	{
		const char* name = "maxAcTps";
		engineConfiguration->maxAcTps = 40;
		ASSERT_EQ(40.0, getConfigValueByName(name).value_or(-1));
		setConfigValueByName(name, 103);
		ASSERT_EQ(103.0, getConfigValueByName(name).value_or(-1));
	}

	{
		const char* name = "multisparkMaxSparkingAngle";
		setConfigValueByName(name, 13);
		ASSERT_EQ(13.0, getConfigValueByName(name).value_or(-1));
	}

	// A scaled field keeps its fraction: it used to be truncated to a whole number before scaling
	{
		const char* name = "clutchPositionDownVoltage";
		setConfigValueByName(name, 2.37);
		ASSERT_NEAR(2.37, getConfigValueByName(name).value_or(-1), EPS3D);
	}
}
