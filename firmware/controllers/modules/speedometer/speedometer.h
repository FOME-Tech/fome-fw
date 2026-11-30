#pragma once

// Configuration sequence step, see config_steps.cpp
void stopSpeedometer();
void startSpeedometer(bool isStartup);

class SpeedometerModule : public EngineModule {
public:
	void onFastCallback() override;
};
