#include "pch.h"

#include "speedometer.h"

static SimplePwm speedoPwm("speedo");

static ConfiguredPwm speedoOutput(speedoPwm);

void SpeedometerModule::onFastCallback() {
	if (!speedoOutput.isRunning()) {
		return;
	}

	float kph = Sensor::getOrZero(SensorType::VehicleSpeed);
	float kps = kph * (1. / 3600);
	float freq = kps * engineConfiguration->speedometerPulsePerKm;

	if (freq < 1) {
		freq = NAN;
	}

	speedoPwm.setFrequency(freq);
}

void stopSpeedometer() {
	speedoOutput.stopIfUnwanted(isBrainPinValid(engineConfiguration->speedometerOutputPin));
}

void startSpeedometer(bool isStartup) {
	// Frequency is set by onFastCallback
	speedoOutput.startIfWanted(
			isStartup,
			isBrainPinValid(engineConfiguration->speedometerOutputPin),
			"Speedometer",
			&enginePins.speedoOut,
			NAN,
			0.5f);
}
