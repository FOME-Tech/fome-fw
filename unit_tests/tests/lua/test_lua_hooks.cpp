#include "pch.h"
#include "rusefi_lua.h"
#include "lua_hooks.h"

TEST(LuaHooks, TestCrc8) {
	const char* realHDdata = R"(

	function testFunc()
		return crc8_j1850({0x13, 0x57, 0x13, 0x45, 0x00, 0xe8, 0x5c }, 7)
	end

	)";
	EXPECT_EQ(testLuaReturnsNumberOrNil(realHDdata).value_or(0), 0x86);

	const char* crc8scripts = R"(

	function testFunc()
		return crc8_j1850({0x31,0x32,0x32 }, 2)
	end

	)";
	EXPECT_EQ(testLuaReturnsNumberOrNil(crc8scripts).value_or(0), 0x43);
}

TEST(LuaHooks, TestGetCalibration) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	const char* sourceCode = R"(

	function testFunc()
		return getCalibration("cranking.rpm")
	end

	)";
	EXPECT_EQ(testLuaReturnsNumber(sourceCode), 550);
}

TEST(LuaHooks, TestSetCalibration) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	const char* sourceCode = R"(
	
		function testFunc()
			setCalibration("cranking.rpm", 900, false)
			return getCalibration("cranking.rpm")
		end
	
		)";
	EXPECT_EQ(testLuaReturnsNumber(sourceCode), 900);
}

TEST(LuaHooks, TestGetSensorByName) {
	const char* getSensorTestByName = R"(

	function testFunc()
		return getSensor("CLT")
	end

	)";

	// Test failed sensor, returns nil
	Sensor::resetMockValue(SensorType::Clt);
	EXPECT_EQ(testLuaReturnsNumberOrNil(getSensorTestByName), unexpected);

	// Now test with a value, returns value
	Sensor::setMockValue(SensorType::Clt, 33);
	EXPECT_EQ(testLuaReturnsNumberOrNil(getSensorTestByName).value_or(0), 33);
}

TEST(LuaHooks, Table3d) {
	const char* tableTest = R"(
	function testFunc()
		return table3d(2, 1000, 40)
	end
	)";

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	setTable(config->scriptTable2, (uint8_t)33);
	EXPECT_EQ(testLuaReturnsNumber(tableTest), 33);

	setTable(config->scriptTable2, (uint8_t)14);
	EXPECT_EQ(testLuaReturnsNumber(tableTest), 14);
}

TEST(LuaHooks, CanTxChannel) {
	// channel 1 valid
	EXPECT_NO_THROW(testLuaExecString("txCan(1, 0, 0, {0})"));

	// channel 0 invalid
	EXPECT_ANY_THROW(testLuaExecString("txCan(0, 0, 0, {0})"));
}

TEST(LuaHooks, CanTxId) {
	// std ID ok
	EXPECT_NO_THROW(testLuaExecString("txCan(1, 2047, 0, {0})"));
	// std ID too high
	EXPECT_ANY_THROW(testLuaExecString("txCan(1, 2048, 0, {0})"));

	// ext ID ok
	EXPECT_NO_THROW(testLuaExecString("txCan(1, 536870911, 1, {0})"));
	// ext ID too high
	EXPECT_ANY_THROW(testLuaExecString("txCan(1, 536870912, 1, {0})"));
}

TEST(LuaHooks, CanTxDataLength) {
	// valid: DLC = 0
	EXPECT_NO_THROW(testLuaExecString("txCan(1, 0, 0, {})"));
	// valid: DLC = 1
	EXPECT_NO_THROW(testLuaExecString("txCan(1, 0, 0, {0})"));
	// valid: DLC = 8
	EXPECT_NO_THROW(testLuaExecString("txCan(1, 0, 0, {1, 2, 3, 4, 5, 6, 7, 8})"));

	// invalid: DLC = 9
	EXPECT_ANY_THROW(testLuaExecString("txCan(1, 0, 0, {1, 2, 3, 4, 5, 6, 7, 8, 9})"));

	// invalid: is a table, but contains a not-number
	EXPECT_ANY_THROW(testLuaExecString("txCan(1, 0, 0, {1, 2, 3, 'hello', 5, 6})"));

	// invalid: not a table
	EXPECT_ANY_THROW(testLuaExecString("txCan(1, 0, 0, 26)"));
}

TEST(LuaHooks, LuaInterpolate) {
	EXPECT_EQ(
			testLuaReturnsNumber(R"(
			function testFunc()
				return interpolate(1, 10, 5, 50, 3)
			end
			)"),
			30);
}

TEST(LuaHooks, TestLuaTimer) {
	EXPECT_EQ(
			testLuaReturnsNumber(R"(
			function testFunc()
				local a = Timer.new()
				a:reset()
				return a:getElapsedSeconds()
			end
			)"),
			0);
}

static const char* sensorTest = R"(
function testFunc()
	local sens = Sensor.new("CLT")
	
	-- Check valid sensor
	sens:set(33)
	if getSensor("CLT") ~= 33 then
		return 1
	end

	-- Check invalidation
	sens:invalidate()
	if getSensor("CLT") then
		return 2
	end

	return 0
end
)";

TEST(LuaHooks, LuaSensor) {
	EXPECT_EQ(testLuaReturnsNumber(sensorTest), 0);

	// Ensure that the sensor got unregistered on teardown of the Lua interpreter
	EXPECT_FALSE(Sensor::hasSensor(SensorType::Clt));
}

static const char* pidTest = R"(
function testFunc()
	local pid = Pid.new(0.5, 0, 0, -10, 10)

	-- delta is -4, output -2
	if pid:get(3, 7) ~= -2 then
		return 1
	end

	-- delta is 6, output 3
	if pid:get(4, -2) ~= 3 then
		return 2
	end

	-- test clamping
	if pid:get(0, 100) ~= -10 then
		return 3
	end

	if pid:get(0, -100) ~= 10 then
		return 4
	end

	return 0
end
)";

TEST(LuaHooks, LuaPid) {
	EXPECT_EQ(testLuaReturnsNumber(pidTest), 0);
}

TEST(LuaHooks, TestPersistentValues) {
	// EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	EXPECT_ANY_THROW(testLuaExecString("getPersistentValue(0)"));
	EXPECT_NO_THROW(testLuaExecString("getPersistentValue(1)"));
	EXPECT_NO_THROW(testLuaExecString("getPersistentValue(64)"));
	EXPECT_ANY_THROW(testLuaExecString("getPersistentValue(65)"));

	const char* initialCode = R"(
	function testFunc()
		return getPersistentValue(1)
	end
	)";
	EXPECT_EQ(testLuaReturnsNumber(initialCode), 0);

	EXPECT_ANY_THROW(testLuaExecString("storePersistentValue(0, 1)"));
	EXPECT_NO_THROW(testLuaExecString("storePersistentValue(1, 1)"));
	EXPECT_NO_THROW(testLuaExecString("storePersistentValue(64, 1)"));
	EXPECT_ANY_THROW(testLuaExecString("storePersistentValue(65, 1)"));

	const char* storeRetrieveCode = R"(
	function testFunc()
		storePersistentValue(1, 1.5)
		return getPersistentValue(1)
	end
	)";
	EXPECT_EQ(testLuaReturnsNumber(storeRetrieveCode), 1.5);
}

// NaN or infinity, such as from a divide by zero in the script, must not get in to engine control
TEST(LuaHooks, SettersRejectNonFinite) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// Everything up to the number to set
	const char* setters[] = {
			"setTickRate(",
			"storePersistentValue(1, ",
			"setSparkSkipRatio(",
			"setBoostTargetAdd(",
			"setBoostTargetMult(",
			"setBoostDutyAdd(",
			"setIdleAdd(",
			"setIdleAddRpm(",
			"setTimingAdd(",
			"setTimingMult(",
			"setFuelAdd(",
			"setFuelMult(",
			"setCalibration(\"cranking.rpm\", ",
	};

	for (auto setter : setters) {
		for (auto bad : {"0/0", "-(0/0)", "1/0", "-1/0"}) {
			auto script = std::string(setter) + bad + ")";
			EXPECT_ANY_THROW(testLuaExecString(script.c_str())) << script;
		}

		auto script = std::string(setter) + "1)";
		EXPECT_NO_THROW(testLuaExecString(script.c_str())) << script;
	}

	// The last good value stays
	testLuaExecString("setFuelMult(1.25)");
	EXPECT_ANY_THROW(testLuaExecString("setFuelMult(0/0)"));
	EXPECT_FLOAT_EQ(1.25f, engine->engineState.lua.fuelMult);
}

TEST(LuaHooks, LookupsRejectNonFinite) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	EXPECT_NO_THROW(testLuaExecString("table3d(1, 1000, 40)"));
	EXPECT_NO_THROW(testLuaExecString("curve(1, 40)"));
	EXPECT_NO_THROW(testLuaExecString("interpolate(1, 10, 5, 50, 3)"));

	for (std::string bad : {"0/0", "-(0/0)", "1/0", "-1/0"}) {
		EXPECT_ANY_THROW(testLuaExecString(("table3d(1, " + bad + ", 40)").c_str())) << bad;
		EXPECT_ANY_THROW(testLuaExecString(("table3d(1, 1000, " + bad + ")").c_str())) << bad;
		EXPECT_ANY_THROW(testLuaExecString(("curve(1, " + bad + ")").c_str())) << bad;
		EXPECT_ANY_THROW(testLuaExecString(("interpolate(1, 10, 5, 50, " + bad + ")").c_str())) << bad;
	}

	// Both points at the same X: there's no line through them
	EXPECT_ANY_THROW(testLuaExecString("interpolate(1, 10, 1, 50, 3)"));
}

TEST(LuaHooks, PidRecoversFromNan) {
	const char* script = R"(
	function testFunc()
		local pid = Pid.new(1, 1, 0, -100, 100)
		pid:get(0/0, 5)
		local output = pid:get(10, 5)

		-- P = 5, plus a little from I
		if output > 4.9 and output < 5.1 then
			return 0
		end
		return 1
	end
	)";
	EXPECT_EQ(testLuaReturnsNumber(script), 0);
}

TEST(LuaHooks, SensorNonFiniteIsInvalid) {
	const char* script = R"(
	function testFunc()
		local sensor = Sensor.new("clt")
		sensor:set(33)
		if getSensor("clt") ~= 33 then
			return 1
		end

		sensor:set(0/0)
		if getSensor("clt") ~= nil then
			return 2
		end

		return 0
	end
	)";
	EXPECT_EQ(testLuaReturnsNumber(script), 0);
}

TEST(LuaHooks, TestGetChannel_InjectorPulseWidth) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	engine->outputChannels.actualLastInjection = 0;

	EXPECT_EQ(
			testLuaReturnsNumber(R"(
		function testFunc()
			return getChannel("InjectorPulseWidth")
		end
	)"),
			0);

	engine->outputChannels.actualLastInjection = 1.23f;

	EXPECT_NEAR(
			testLuaReturnsNumber(R"(
		function testFunc()
			return getChannel("InjectorPulseWidth")
		end
	)"),
			1.23f,
			1e-4f);

	engine->outputChannels.actualLastInjection = 4.56f;

	EXPECT_NEAR(
			testLuaReturnsNumber(R"(
		function testFunc()
			return getChannel("inJECtorpuLSeWiDtH")
		end
	)"),
			4.56f,
			1e-4f);
}

TEST(LuaHooks, TestGetChannel_InjectorDutyWhenStopped) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	Sensor::setMockValue(SensorType::Rpm, 0);
	engine->engineState.injectionDuration = 5;

	EXPECT_EQ(
			testLuaReturnsNumber(R"(
		function testFunc()
			return getChannel("InjectorDutyCycle")
		end
	)"),
			0);
}

TEST(LuaHooks, TestGetChannel_AfrPreservesFraction) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// AFR = Lambda1 * stoichRatioPrimary
	Sensor::setMockValue(SensorType::Lambda1, 0.93f);
	engineConfiguration->stoichRatioPrimary = 14.7f; // 13.671

	EXPECT_NEAR(
			testLuaReturnsNumber(R"(
		function testFunc()
			return getChannel("AFR")
		end
	)"),
			13.671f,
			1e-4f);
}

TEST(LuaHooks, TestGetChannel_InvalidNameThrows) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	EXPECT_ANY_THROW(testLuaExecString(R"(
		getChannel("DefinitelyNotAChannel")
	)"));
}

// A script that gives the duty as a percentage, for example, gets a fully on output, not a critical error
TEST(LuaHooks, StartPwmLimitsDuty) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engineConfiguration->luaOutputPins[0] = Gpio::G2;
	engineConfiguration->luaOutputPins[1] = Gpio::G3;
	engineConfiguration->luaOutputPins[2] = Gpio::G4;

	testLuaExecString(R"(
		startPwm(0, 100, 50)
		startPwm(1, 100, -1)
		startPwm(2, 100, 0.4)
	)");

	const auto& tooHigh = enginePins.luaOutputPins[0];
	const auto& tooLow = enginePins.luaOutputPins[1];
	const auto& inRange = enginePins.luaOutputPins[2];

	// Two cycles of 10 ms, 1 ms at a time
	int inRangeOnCount = 0;
	for (int i = 0; i < 20; i++) {
		eth.moveTimeForwardAndInvokeEventsUs(1000);
		EXPECT_TRUE(tooHigh.getLogicValue());
		EXPECT_FALSE(tooLow.getLogicValue());
		inRangeOnCount += inRange.getLogicValue();
	}
	EXPECT_NEAR(inRangeOnCount, 8, 1);

	luaDeInitPins();
}
