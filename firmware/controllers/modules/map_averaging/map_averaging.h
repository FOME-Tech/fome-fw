/**
 * @file	map_averaging.h
 *
 * @date Dec 11, 2013
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

#include "sensor_converter_func.h"
#include "map_cylinder_balance.h"

// allow smoothing up to number of cylinders
#define MAX_MAP_BUFFER_LENGTH (MAX_CYLINDER_COUNT)

class MapAverager : public StoredValueSensor {
public:
	MapAverager(SensorType type, efidur_t timeout)
		: StoredValueSensor(type, timeout) {}

	void start(uint8_t cylinderNumber);
	void stop();

	SensorResult submit(float sensorVolts);

	void onSample(float map, uint8_t cylinderNumber, efitick_t sampleTime);

	// When the current reading's air was in the manifold: the middle of the sampling window it came from, which is
	// earlier than when it was published. With a running minimum, that's the window that had the lowest reading.
	efitick_t getSampleTime() const;

	void setFunction(SensorConverter& func) {
		m_function = &func;
	}

	void showInfo(const char* sensorName) const override;

private:
	SensorConverter* m_function = nullptr;

	bool m_isAveraging = false;
	size_t m_counter = 0;
	size_t m_lastCounter = 0;
	float m_sum = 0;
	uint8_t m_cylinderNumber = 0;

	// When the current window started
	efitick_t m_windowStart = 0;
	// See getSampleTime()
	efitick_t m_sampleTime = 0;
};

MapAverager& getMapAvg(size_t idx);

class MapAveragingModule : public EngineModule {
public:
	void onConfigurationChange() override;

	void onFastCallback() override;
	void onEnginePhase(float rpm, const EnginePhaseInfo& phase) override;

	void submitSample(float voltsMap1, float voltsMap2);

	MapCylinderBalance& cylinderBalance() {
		return m_cylinderBalance;
	}

private:
	MapCylinderBalance m_cylinderBalance;

	// The running minimum's length last applied, 0 for none: each Engine starts with an empty buffer
	int m_appliedBufferLength = 0;
};
