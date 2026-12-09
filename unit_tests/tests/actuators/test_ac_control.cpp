#include "pch.h"

#include "ac_control.h"

static bool getAcPressureOk(EngineTestHelper& eth) {
	// Step past the switch debounce, so each reading is a fresh one
	eth.moveTimeForwardMs(20);
	engine->updateSwitchInputs();
	return engine->module<AcController>()->acPressureSwitchState;
}

TEST(AcControl, PressureSwitch) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	// No pressure switch configured: pressure is assumed OK
	EXPECT_TRUE(getAcPressureOk(eth));

	// Configure a switch, applied by burn like a user would
	engineConfiguration->acPressureSwitch = Gpio::G2;
	engineConfiguration->acPressureSwitchMode = PI_DEFAULT;
	incrementGlobalConfigurationVersion();

	setMockState(Gpio::G2, false);
	EXPECT_FALSE(getAcPressureOk(eth));

	setMockState(Gpio::G2, true);
	EXPECT_TRUE(getAcPressureOk(eth));

	// Remove the switch while it reads bad pressure: back to assumed OK, not stuck at the last reading
	setMockState(Gpio::G2, false);
	EXPECT_FALSE(getAcPressureOk(eth));
	engineConfiguration->acPressureSwitch = Gpio::Unassigned;
	incrementGlobalConfigurationVersion();
	EXPECT_TRUE(getAcPressureOk(eth));
}
