/**
 * @file frequency_sensor.cpp
 */

#include "pch.h"

#include "frequency_sensor.h"

#include "digital_input_exti.h"

// Callback adapter since we can't pass a member function to a callback
static void freqSensorExtiCallback(void* arg, efitick_t nowNt, bool) {
	reinterpret_cast<FrequencySensor*>(arg)->onEdge(nowNt);
}

void FrequencySensor::initIfValid(brain_pin_e pin, SensorConverter& converter, float filterParameter) {
	if (!isBrainPinValid(pin)) {
		return;
	}

	// Filter parameter greater than or equal to 0.5 impossible as it causes filter instability, clamp
	// far under that value.
	if (filterParameter > 0.35f) {
		filterParameter = 0.35f;
	}

	// Below 0.001 the biquad coefficients lose too much precision to float32 rounding, and an
	// unconfigured (zero) parameter would otherwise wedge the filter's output at zero.
	if (filterParameter < 0.001f) {
		filterParameter = 0.001f;
	}

	// The edge interrupt uses the filter, so only touch it when it actually changes
	if (filterParameter != m_filterParameter) {
		m_filter.configureLowpass(1, filterParameter);
		m_filterParameter = filterParameter;
	}

	setFunction(converter);

	if (m_pin != pin) {
		m_pin = pin;

#if EFI_PROD_CODE
		// todo: refactor https://github.com/rusefi/rusefi/issues/2123
		efiExtiEnablePin(
				getSensorName(),
				pin,
				PAL_EVENT_MODE_FALLING_EDGE,
				freqSensorExtiCallback,
				reinterpret_cast<void*>(this));
#endif // EFI_PROD_CODE
	}

	Register();
}

void FrequencySensor::deInit(brain_pin_e keepPin) {
	if (!isBrainPinValid(m_pin) || m_pin == keepPin) {
		return;
	}

#if EFI_PROD_CODE
	efiExtiDisablePin(m_pin);
#endif

	m_pin = Gpio::Unassigned;

	unregister();
}

void FrequencySensor::onEdge(efitick_t nowNt) {
	eventCounter++;
	float period = m_edgeTimer.getElapsedSecondsAndReset(nowNt);

	// The first edge after a gap longer than the timeout (the sensor already reads invalid by then) has no previous
	// edge to measure from: the signal has just started, or the CPU stalled (an F4 does while it writes flash). Its
	// "period" is the gap, which would drag the filter down. Measure from this edge instead.
	efidur_t timeout = getTimeoutPeriod();
	if (timeout.count() != 0 && period > NT2USF(timeout.count()) * 1e-6f) {
		m_restartFilter = true;
		return;
	}

	float frequency = 1 / period;

	if (useBiQuad) {
		if (m_restartFilter) {
			m_filter.cookSteadyState(frequency);
			m_restartFilter = false;
		}

		frequency = m_filter.filter(frequency);
	}

	postRawValue(frequency, nowNt);
}
