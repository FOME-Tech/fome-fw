#pragma once

#include "sensor.h"

class FallbackSensor final : public Sensor {
public:
	FallbackSensor(SensorType outputType, SensorType primarySensor, SensorType fallbackSensor)
		: Sensor(outputType)
		, m_primary(primarySensor)
		, m_fallback(fallbackSensor) {}

	SensorResult get() const override {
		auto primary = Sensor::get(m_primary);

		if (primary) {
			return primary;
		}

		return Sensor::get(m_fallback);
	}

	// The rate of whichever sensor get() is reading, never a mix
	SensorResult getRate() const override {
		if (Sensor::get(m_primary)) {
			return Sensor::getRate(m_primary);
		}

		return Sensor::getRate(m_fallback);
	}

	bool dependsOn(SensorType other) const override {
		return Sensor::dependsOn(m_primary, other) || Sensor::dependsOn(m_fallback, other);
	}

	void showInfo(const char* sensorName) const override;

private:
	const SensorType m_primary;
	const SensorType m_fallback;
};
