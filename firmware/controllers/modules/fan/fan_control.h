#pragma once

#include "fan_control_generated.h"
#include "pwm_generator_logic.h"

struct FanController : public EngineModule, public fan_control_s {
	void onConfigurationStop() override;
	void onConfigurationChange() override;
	void onSlowCallback() override;

	void onIgnitionStateChanged(bool ignitionOn) override;

	void benchTest();

private:
	bool getState(bool acActive, bool lastState);
	float getPwmDuty(bool acActive);

	bool isPwmWanted();

	bool m_ignitionState = false;
	Timer m_benchTestTimer;

	// PWM mode. Without it the fan's output pin is switched on and off.
	SimplePwm m_pwm;
	ConfiguredPwm m_pwmOutput{m_pwm};

protected:
	virtual const char* getName() = 0;
	virtual OutputPin& getPin() = 0;
	// The configured pin of getPin()
	virtual Gpio getPinSetting() = 0;
	virtual float getFanOnTemp() = 0;
	virtual float getFanOffTemp() = 0;
	virtual bool enableWithAc() = 0;
	virtual bool disableWhenStopped() = 0;
	virtual uint8_t disableAtSpeed() = 0;

	// PWM mode methods
	virtual bool usePwmMode() = 0;
	virtual float getAcOffDuty(float clt) = 0;
	virtual float getAcOnDuty(float clt) = 0;
};

struct FanControl1 : public FanController {
	const char* getName() override {
		return "Fan1";
	}

	OutputPin& getPin() override {
		return enginePins.fanRelay;
	}

	Gpio getPinSetting() override {
		return engineConfiguration->fanPin;
	}

	float getFanOnTemp() override {
		return engineConfiguration->fanOnTemperature;
	}

	float getFanOffTemp() override {
		return engineConfiguration->fanOffTemperature;
	}

	bool enableWithAc() override {
		return engineConfiguration->enableFan1WithAc;
	}

	bool disableWhenStopped() override {
		return engineConfiguration->disableFan1WhenStopped;
	}

	uint8_t disableAtSpeed() override {
		return engineConfiguration->disableFan1AtSpeed;
	}

	// PWM mode methods
	bool usePwmMode() override {
		return engineConfiguration->fan1UsePwmMode;
	}

	float getAcOffDuty(float clt) override;
	float getAcOnDuty(float clt) override;
};

struct FanControl2 : public FanController {
	const char* getName() override {
		return "Fan2";
	}

	OutputPin& getPin() override {
		return enginePins.fanRelay2;
	}

	Gpio getPinSetting() override {
		return engineConfiguration->fan2Pin;
	}

	float getFanOnTemp() override {
		return engineConfiguration->fan2OnTemperature;
	}

	float getFanOffTemp() override {
		return engineConfiguration->fan2OffTemperature;
	}

	bool enableWithAc() override {
		return engineConfiguration->enableFan2WithAc;
	}

	bool disableWhenStopped() override {
		return engineConfiguration->disableFan2WhenStopped;
	}

	uint8_t disableAtSpeed() override {
		return engineConfiguration->disableFan2AtSpeed;
	}

	// PWM mode methods
	bool usePwmMode() override {
		return engineConfiguration->fan2UsePwmMode;
	}

	float getAcOffDuty(float clt) override;
	float getAcOnDuty(float clt) override;
};
