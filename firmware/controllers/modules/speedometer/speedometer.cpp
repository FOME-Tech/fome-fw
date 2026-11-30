#include "pch.h"

#include "speedometer.h"

void SpeedometerModule::onFastCallback() {
	if (!m_output.isRunning()) {
		return;
	}

	float kph = Sensor::getOrZero(SensorType::VehicleSpeed);
	float kps = kph * (1. / 3600);
	float freq = kps * engineConfiguration->speedometerPulsePerKm;

	if (freq < 1) {
		freq = NAN;
	}

	m_pwm.setFrequency(freq);
}

void SpeedometerModule::onConfigurationStop() {
	m_output.stopIfUnwanted(isBrainPinValid(engineConfiguration->speedometerOutputPin));
}

void SpeedometerModule::onConfigurationChange() {
	// Frequency is set by onFastCallback
	m_output.startIfWanted(
			isBrainPinValid(engineConfiguration->speedometerOutputPin),
			"Speedometer",
			&enginePins.speedoOut,
			NAN,
			0.5f);
}
