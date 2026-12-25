/**
 * @file    stored_value_sensor.h
 * @brief Base class for a sensor that has its value asynchronously
 * set, then later retrieved by a consumer.
 *
 * @date September 12, 2019
 * @author Matthew Kennedy, (c) 2019-2020
 */

#pragma once

#include "sensor.h"

#include "efitime.h"

#include <cmath>

/**
 * @brief Base class for sensors that compute a value on one thread, and want
 * to make it available to consumers asynchronously.
 *
 * Common examples include sensors that have to do heavy lifting to produce
 * a reading, and don't want to perform that conversion at the time of
 * consumption.
 *
 * To use this class, create a class for your sensor that inherits StoredValueSensor,
 * and call Invalidate() and SetValidValue(float) as appropriate when readings are available
 * (or known to be invalid) for your sensor.
 *
 * Consumers will retrieve the last set (or invalidated) value.
 */
class StoredValueSensor : public Sensor {
public:
	SensorResult get() const final override {
		auto result = m_result;

		// Result is already failed, return that so that we get the real error code instead of a timeout
		if (!result) {
			return result;
		}

		if (m_timeoutPeriod.count() != 0) { // zero m_timeoutPeriod means value lasts forever
			efitick_t now = getTimeNowNt();

			// Nothing could update during the latest stall (a flash write stalls the CPU), so for a value from
			// before it, the stall doesn't count towards its age (while it's still going, up to its start). A value
			// that was fresh then stays valid across it, but one that had already timed out stays timed out.
			if (m_lastUpdate < Sensor::s_stallStartNt) {
				int64_t stallEnd = std::min<int64_t>(Sensor::s_stallEndNt, now);
				now = now - (stallEnd - Sensor::s_stallStartNt);
			}

			if (now - m_timeoutPeriod > m_lastUpdate) {
				return UnexpectedCode::Timeout;
			}
		}

		return result;
	}

	StoredValueSensor(SensorType type, efidur_t timeoutNt)
		: Sensor(type)
		, m_result(unexpected)
		, m_timeoutPeriod(timeoutNt) {}

	// Invalidate the stored value.
	void invalidate() {
		m_result = unexpected;
		onInvalidate();
	}

	// Invalidate the stored value with an error code
	void invalidate(UnexpectedCode why) {
		m_result = why;
		onInvalidate();
	}

	// A new reading is available: set and validate a new value for the sensor.
	// NaN or infinity isn't a reading, so that invalidates the sensor instead.
	void setValidValue(float value, efitick_t timestamp) {
		if (!std::isfinite(value)) {
			invalidate();
			return;
		}

		// Set value before valid - so we don't briefly have the valid bit set on an invalid value
		m_result = value;
		m_lastUpdate = timestamp;
		onNewValue(value, timestamp);
	}

	void showInfo(const char*) const override {}

	virtual void setTimeout(int timeoutMs) {
		m_timeoutPeriod = MS2NT(timeoutMs);
	}

protected:
	efidur_t getTimeoutPeriod() const {
		return m_timeoutPeriod;
	}

	// Hooks for a subclass that tracks something across readings, such as RateSensor
	virtual void onNewValue(float /*value*/, efitick_t /*timestamp*/) {}
	virtual void onInvalidate() {}

private:
	SensorResult m_result;

	efidur_t m_timeoutPeriod;
	efitick_t m_lastUpdate;
};
