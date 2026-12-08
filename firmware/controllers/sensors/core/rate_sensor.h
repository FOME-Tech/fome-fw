/**
 * @file    rate_sensor.h
 * @brief Rate of change of a sensor's reading, worked out as readings arrive.
 *
 * A consumer that differentiates a reading itself, in a control loop that runs faster than the sensor
 * updates, sees zero on most ticks and a spike on the tick a new reading lands. Here the rate is taken
 * between readings at least minInterval apart, using the readings' own timestamps, and held in between,
 * so a consumer at any rate sees a steady value.
 *
 * The interval also sets the noise floor: a reading quantized to q, differenced over T, has a rate
 * resolution of q / T, and the rate lags the reading by about T / 2. Pick it to span several updates
 * of a quantized or noisy sensor.
 */

#pragma once

#include "stored_value_sensor.h"

class RateTracker {
public:
	explicit RateTracker(efidur_t minInterval)
		: m_minInterval(minInterval) {}

	// A new reading. A reference reading older than maxGap is stale (the sensor stopped updating in
	// between), so start over from this one. Zero maxGap means no limit.
	void update(float value, efitick_t timestamp, efidur_t maxGap) {
		int64_t sinceReference = timestamp - m_referenceTime;

		if (!m_hasReference || sinceReference < 0 || (maxGap.count() != 0 && sinceReference > maxGap.count())) {
			startOver(value, timestamp);
			return;
		}

		if (sinceReference < m_minInterval.count()) {
			// Too soon: keep holding the last rate
			return;
		}

		float seconds = NT2USF(sinceReference) / US_PER_SECOND;
		// Rate before valid, so a reader never sees the valid flag on a stale rate
		m_rate = (value - m_referenceValue) / seconds;
		m_valid = true;

		m_referenceValue = value;
		m_referenceTime = timestamp;
	}

	void reset() {
		m_hasReference = false;
		m_valid = false;
	}

	SensorResult get() const {
		if (!m_valid) {
			return unexpected;
		}

		return m_rate;
	}

private:
	void startOver(float value, efitick_t timestamp) {
		m_valid = false;
		m_referenceValue = value;
		m_referenceTime = timestamp;
		m_hasReference = true;
	}

	const efidur_t m_minInterval;
	efitick_t m_referenceTime;
	float m_referenceValue = 0;
	float m_rate = 0;
	bool m_hasReference = false;
	bool m_valid = false;
};

/**
 * Adds rate tracking to a StoredValueSensor (or anything derived from it), so Sensor::getRate() works
 * for it. Opt-in: only the sensors something differentiates pay for the tracker.
 *
 * For example:
 *   static RateSensor<StoredValueSensor> wheel(MS2NT(50), SensorType::WheelSpeedLF, MS2NT(500));
 */
template <typename TBase>
class RateSensor : public TBase {
public:
	template <typename... TArgs>
	explicit RateSensor(efidur_t rateInterval, TArgs&&... args)
		: TBase(std::forward<TArgs>(args)...)
		, m_rate(rateInterval) {}

	SensorResult getRate() const override {
		// No rate for a reading that's invalid or timed out
		auto value = TBase::get();
		if (!value) {
			return value;
		}

		return m_rate.get();
	}

protected:
	void onNewValue(float value, efitick_t timestamp) override {
		m_rate.update(value, timestamp, this->getTimeoutPeriod());
	}

	void onInvalidate() override {
		m_rate.reset();
	}

private:
	RateTracker m_rate;
};
