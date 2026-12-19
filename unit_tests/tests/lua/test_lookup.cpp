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

TEST(LuaBasic, configLookupKinds) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// Names are case insensitive
	engineConfiguration->launchRpm = 2500;
	EXPECT_EQ(2500, getConfigValueByName("LAUNCHRPM").value_or(-1));

	// An unknown name isn't found, and setting it changes nothing
	EXPECT_FALSE(getConfigValueByName("noSuchSetting"));
	setConfigValueByName("noSuchSetting", 5);

	// Signed
	setConfigValueByName("knockNoiseThreshold", -12);
	EXPECT_EQ(-12, engineConfiguration->knockNoiseThreshold);
	EXPECT_EQ(-12, getConfigValueByName("knockNoiseThreshold").value_or(0));

	// Stored in steps of 50 RPM: rounds to the nearest step
	setConfigValueByName("tachSweepMax", 6020);
	EXPECT_EQ(6000, (float)engineConfiguration->tachSweepMax);
	setConfigValueByName("tachSweepMax", 6030);
	EXPECT_EQ(6050, (float)engineConfiguration->tachSweepMax);
	EXPECT_EQ(6050, getConfigValueByName("tachSweepMax").value_or(-1));

	// A bit high in its group, without changing its neighbours
	engineConfiguration->brakePedalPinInverted = false;
	engineConfiguration->launchActivateInverted = true;
	setConfigValueByName("brakePedalPinInverted", 1);
	EXPECT_TRUE(engineConfiguration->brakePedalPinInverted);
	EXPECT_EQ(1, getConfigValueByName("brakePedalPinInverted").value_or(-1));
	setConfigValueByName("brakePedalPinInverted", 0);
	EXPECT_FALSE(engineConfiguration->brakePedalPinInverted);
	EXPECT_EQ(0, getConfigValueByName("brakePedalPinInverted").value_or(-1));
	EXPECT_TRUE(engineConfiguration->launchActivateInverted);
}

TEST(LuaBasic, outputLookup) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engine->outputChannels.vehicleSpeedKph = 88;
	EXPECT_EQ(88, getOutputValueByName("vehicleSpeedKph").value_or(-1));
	EXPECT_EQ(88, getOutputValueByName("VEHICLESPEEDKPH").value_or(-1));

	// Scaled
	engine->outputChannels.VBatt = 13.8f;
	EXPECT_NEAR(13.8, getOutputValueByName("VBatt").value_or(-1), 1e-3);

	// A bit
	engine->outputChannels.isO2HeaterOn = true;
	EXPECT_EQ(1, getOutputValueByName("isO2HeaterOn").value_or(-1));
	engine->outputChannels.isO2HeaterOn = false;
	EXPECT_EQ(0, getOutputValueByName("isO2HeaterOn").value_or(-1));

	EXPECT_FALSE(getOutputValueByName("noSuchOutput"));
}
