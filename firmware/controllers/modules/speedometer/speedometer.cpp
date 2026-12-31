#include "pch.h"

#include "speedometer.h"

void SpeedometerModule::onFastCallback() {
	if (!m_pwm.isRunning()) {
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
	if (!isBrainPinValid(engineConfiguration->speedometerOutputPin)) {
		m_pwm.stop();
	}
}

void SpeedometerModule::onConfigurationChange() {
	// Frequency is set by onFastCallback
	if (isBrainPinValid(engineConfiguration->speedometerOutputPin) && !m_pwm.isRunning()) {
		startSimplePwm(&m_pwm, "Speedometer", &enginePins.speedoOut, NAN, 0.5f);
	}
}
