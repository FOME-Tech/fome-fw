#pragma once

#include "pwm_generator_logic.h"

class SpeedometerModule : public EngineModule {
public:
	void onConfigurationStop() override;
	void onConfigurationChange() override;
	void onFastCallback() override;

private:
	SimplePwm m_pwm{"speedo"};
	ConfiguredPwm m_output{m_pwm};
};
