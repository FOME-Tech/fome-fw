/**
 * @file    sensor.h
 * @brief Base class for sensors.  Inherit this class to implement a new type of sensor.
 *
 * This file defines the basis for all sensor inputs to the ECU, and provides a registry
 * so that consumers may be agnostic to how each sensor may work.
 *
 * HOW TO ADD A NEW SENSOR TYPE:
 *
 * 1. Add an entry to the enum in sensor_type.h.  Be sure to add it ABOVE the placeholder
 *    at the end of the list.
 *
 * 2. In the init/sensor folder, create/modify logic to create an instance of the new sensor,
 *    configure it if necessary, and call its Register() function if it should be enabled.
 *    See init_oil_pressure.cpp for a minimal example.
 *
 * 3. Consume the new sensor with Sensor::get(SensorType::MyNewSensor)
 *
 * Providers:
 *   Instantiate a subclass of Sensor, and implement the Get() function.
 *   Call Register() to install the new sensor in the registry, preparing it for use.
 *
 * Mocking:
 *   The sensor table supports mocking each sensors value.  Call Sensor::SetMockValue to
 *   set a mock value for a particular sensor, and Sensor::ResetMockValue or
 *   Sensor::ResetAllMocks to reset one or all stored mock values.
 *
 * Composite Sensors:
 *   Some sensors may be implemented as composite sensors, ie sensors that depend on other
 *   sensors to determine their reading.  For example, the throttle pedal may have a pair of
 *   potentiometers that provide redundancy for the pedal's position.  Each one may be its
 *   own sensor, then with one "master" sensors that combines the results of the others, and
 *   provides validation of whether the readings agree.
 *
 * @date September 12, 2019
 * @author Matthew Kennedy, (c) 2019
 */

#pragma once

#include "sensor_type.h"
#include <rusefi/expected.h>

using SensorResult = expected<float>;

// Fwd declare - nobody outside of Sensor.cpp needs to see inside this type
class SensorRegistryEntry;

class Sensor {
public:
	// Register this sensor in the sensor registry.
	// Returns true if registration succeeded, or false if
	// another sensor of the same type is already registered,
	// or if this sensor would end up reading itself.
	bool Register();

	// Print information about this sensor
	virtual void showInfo(const char* sensorName) const = 0;

	// Print information about all sensors
	static void showAllSensorInfo();

	// Print information about a particular sensor
	static void showInfo(SensorType type);

	// Remove all sensors from the sensor registry - tread carefully if you use this outside of a unit test
	static void resetRegistry();

	/*
	 * Static helper for sensor lookup
	 */
	static const Sensor* getSensorOfType(SensorType type);

	/*
	 * Get a reading from the specified sensor.
	 */
	static SensorResult get(SensorType type);

	/*
	 * Get the rate of change of the specified sensor's reading, in its units per second. Only sensors
	 * that track their rate provide one (see RateSensor); for the rest, and whenever the reading itself
	 * is invalid, the result is unexpected.
	 */
	static SensorResult getRate(SensorType type);

	/*
	 * Get a reading from the specified sensor, or zero if unavailable.
	 */
	static float getOrZero(SensorType type) {
		return Sensor::get(type).value_or(0);
	}

	/*
	 * Get a raw (unconverted) value from the sensor, if available.
	 */
	static float getRaw(SensorType type);

	/*
	 * Get whether a sensor is redundant (a composite of multiple other sensors that can check consistency between them)
	 */
	static bool isRedundant(SensorType type);

	/*
	 * Query whether there is a sensor of a particular type currently registered.
	 */
	static bool hasSensor(SensorType type);

	/*
	 * Mock a value for a particular sensor.
	 */
	static void setMockValue(SensorType type, float value, bool mockRedundant = false);

	static void setInvalidMockValue(SensorType type);

	/*
	 * Mock the rate of change of a particular sensor. Only reported while the sensor's reading is valid
	 * (mocked or real). Cleared by resetMockValue() and resetAllMocks().
	 */
	static void setMockRate(SensorType type, float rate);

	/*
	 * Reset mock for a particular sensor.
	 */
	static void resetMockValue(SensorType type);

	/*
	 * Reset mocking for all sensors.
	 */
	static void resetAllMocks();

	/*
	 * Inhibit sensor timeouts. Used around something that blocks sensor updates, such as erasing flash memory
	 * (which stalls the CPU on some MCUs): the time in between doesn't count towards the age of a reading
	 * taken before it.
	 */
	static void inhibitTimeouts(bool inhibit);

	/*
	 * Get a friendly name for the sensor.
	 * For example, CLT, IAT, Throttle Position 2, etc.
	 */
	const char* getSensorName() const {
		return getSensorName(m_type);
	}
	static const char* getSensorName(SensorType type);

	// Retrieve the current reading from the sensor.
	//
	// Override this in a particular sensor's implementation.  As reading sensors is in many hot paths,
	// it is unwise to synchronously read the sensor or do anything otherwise costly here.  At the most,
	// this should be field lookup and simple math.
	virtual SensorResult get() const = 0;

	// Rate of change of this sensor's reading, per second. Sensors that track it override this.
	virtual SensorResult getRate() const {
		return unexpected;
	}

	// Retrieve whether the sensor is present.  Some sensors may be registered but not present, i.e. if initialization
	// failed.
	virtual bool hasSensor() const {
		return true;
	}

	/*
	 * Get an unconverted value from the sensor, if available.
	 */
	virtual float getRaw() const {
		return 0;
	}

	/*
	 * Get whether this sensor is redundant (backed by multiple other sensors)
	 */
	virtual bool isRedundant() const {
		// By default sensors are not redundant
		return false;
	}

	/*
	 * Get whether this sensor gets its reading from another type of sensor, directly or through others.
	 *
	 * Composite sensors must override this: it's what stops them from being set up to read themselves, which
	 * would recurse forever.
	 */
	virtual bool dependsOn(SensorType /*other*/) const {
		return false;
	}

	/*
	 * Get whether reading one type of sensor involves reading another, or they're the same.
	 */
	static bool dependsOn(SensorType type, SensorType other);

	void unregister();

	SensorType type() const {
		return m_type;
	}

protected:
	// Protected constructor - only subclasses call this
	explicit Sensor(SensorType type)
		: m_type(type) {}

	// The latest stall (inhibitTimeouts()): when it began, and ended (stallOngoing until it does)
	static constexpr efitick_t stallOngoing = INT64_MAX;
	static efitick_t s_stallStartNt;
	static efitick_t s_stallEndNt;

private:
	const SensorType m_type;

	// Get this sensor's index in the list
	constexpr size_t getIndex() {
		return getIndex(m_type);
	}

	// Get the index in the list for a sensor of particular type
	static constexpr size_t getIndex(SensorType type) {
		return static_cast<size_t>(type);
	}

	/*
	 * Static helper for sensor lookup
	 */
	static SensorRegistryEntry* getEntryForType(SensorType type);
};

SensorType findSensorTypeByName(const char* name);
