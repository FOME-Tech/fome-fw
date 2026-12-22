/**
 * @file    proxy_sensor.h
 * @brief A sensor to duplicate a sensor to an additional SensorType.
 *
 * This was built for the use case of "driver throttle intent" where we care what the driver's
 * right foot is doing, but that might mean TPS (cable throttle) or pedal (electronic throttle).
 *
 * @date March 22, 2020
 * @author Matthew Kennedy, (c) 2019
 */

#pragma once

#include "sensor.h"

class ProxySensor final : public Sensor {
public:
	explicit ProxySensor(SensorType type)
		: Sensor(type) {}

	void setProxiedSensor(SensorType proxiedSensor) {
		// We may already be registered, so this needs the same check as Register()
		if (Sensor::dependsOn(proxiedSensor, type())) {
			firmwareError("Sensor \"%s\" can't be a proxy for itself", getSensorName());
			return;
		}

		m_proxiedSensor = proxiedSensor;
	}

	bool dependsOn(SensorType other) const override {
		return Sensor::dependsOn(m_proxiedSensor, other);
	}

	void showInfo(const char* sensorName) const override;

private:
	SensorResult get() const override {
		return Sensor::get(m_proxiedSensor);
	}

	SensorResult getRate() const override {
		return Sensor::getRate(m_proxiedSensor);
	}

	bool hasSensor() const override {
		// query if the underlying sensor exists
		return Sensor::hasSensor(m_proxiedSensor);
	}

	SensorType m_proxiedSensor = SensorType::Invalid;
};
