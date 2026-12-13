#include "pch.h"
#include "auto_generated_sensor.h"

// This struct represents one sensor in the registry.
// It stores whether the sensor should use a mock value,
// the value to use, and if not a pointer to the sensor that
// can provide a real value.
class SensorRegistryEntry {
public:
	const Sensor* getSensor() {
		return m_sensor;
	}

	void setInvalidMockValue() {
		m_useMock = true;
		m_valid = false;
	}

	void setMockValue(float value, bool mockRedundant) {
		m_mockValue = value;
		m_useMock = true;
		m_valid = true;
		m_mockRedundant = mockRedundant;
	}

	void resetMock() {
		m_useMock = false;
		m_mockValue = 0.0f;
	}

	void reset() {
		m_sensor = nullptr;
		resetMock();
	}

	bool Register(Sensor* sensor) {
		// If there's somebody already here - a consumer tried to double-register a sensor
		if (m_sensor && m_sensor != sensor) {
			// This sensor has already been registered. Don't re-register it.
			firmwareError("Duplicate registration for sensor \"%s\"", sensor->getSensorName());
			return false;
		} else {
			// Put the sensor in the registry
			m_sensor = sensor;
			return true;
		}
	}

	void unregister() {
		m_sensor = nullptr;
	}

	// The sensor's own rate. The caller has already checked the reading is valid.
	SensorResult getRate() const {
		if (m_useMock) {
			// A mocked reading has no rate unless one was mocked too
			return unexpected;
		}

		if (const Sensor* s = m_sensor) {
			return s->getRate();
		}

		return UnexpectedCode::Configuration;
	}

	SensorResult get() const {
		// Check if mock
		if (m_useMock) {
			if (!m_valid) {
				return unexpected;
			}
			return m_mockValue;
		}

		// Get the sensor out of the entry
		const Sensor* s = m_sensor;
		if (s) {
			// If this sensor says it doesn't exist, return unexpected
			if (!s->hasSensor()) {
				return UnexpectedCode::Configuration;
			}

			// If we found the sensor, ask it for a result.
			return s->get();
		}

		// We've exhausted all valid ways to return something - sensor not found.
		return UnexpectedCode::Configuration;
	}

	void showInfo(const char* sensorName) const {
		if (m_useMock) {
			efiPrintf("Sensor \"%s\" mocked with value %.2f", sensorName, m_mockValue);
		} else {
			const auto sensor = m_sensor;

			if (sensor) {
				sensor->showInfo(sensorName);
			} else {
				efiPrintf("Sensor \"%s\" is not configured.", sensorName);
			}
		}
	}

	bool hasSensor() const {
		return m_useMock || (m_sensor && m_sensor->hasSensor());
	}

	float getRaw() const {
		const auto sensor = m_sensor;

		if (sensor) {
			return sensor->getRaw();
		}

		// We've exhausted all valid ways to return something - sensor not found.
		return 0;
	}

	bool isRedundant() const {
		const auto sensor = m_sensor;

		if (sensor) {
			return sensor->isRedundant();
		}

		if (m_useMock) {
			return m_mockRedundant;
		}

		return false;
	}

private:
	bool m_useMock = false;
	bool m_valid = false;
	bool m_mockRedundant = false;
	float m_mockValue;
	Sensor* m_sensor = nullptr;
};

static SensorRegistryEntry s_sensorRegistry[static_cast<size_t>(SensorType::PlaceholderLast)] = {};

// Mocked rates are rare (a few per test), so they live in a small table rather than costing every
// registry entry
struct MockRate {
	SensorType type = SensorType::Invalid;
	float rate = 0;
};

static MockRate s_mockRates[4];

static MockRate* findMockRate(SensorType type) {
	for (auto& m : s_mockRates) {
		if (m.type == type) {
			return &m;
		}
	}

	return nullptr;
}

static void resetMockRate(SensorType type) {
	if (auto m = findMockRate(type)) {
		*m = {};
	}
}

bool Sensor::Register() {
	if (dependsOn(m_type)) {
		firmwareError("Sensor \"%s\" depends on itself", getSensorName());
		return false;
	}

	return s_sensorRegistry[getIndex()].Register(this);
}

// This can't recurse forever: nothing that would make a loop ever gets in to the registry
/*static*/ bool Sensor::dependsOn(SensorType type, SensorType other) {
	if (type == other) {
		return true;
	}

	const auto entry = getEntryForType(type);
	const Sensor* sensor = entry ? entry->getSensor() : nullptr;

	return sensor && sensor->dependsOn(other);
}

void Sensor::unregister() {
	auto& entry = s_sensorRegistry[getIndex()];

	if (entry.getSensor() == this) {
		entry.unregister();
	}
}

/*static*/ void Sensor::resetRegistry() {
	// Clear all entries
	for (size_t i = 0; i < efi::size(s_sensorRegistry); i++) {
		auto& entry = s_sensorRegistry[i];

		entry.reset();
	}

	for (auto& m : s_mockRates) {
		m = {};
	}

	// And forget the latest stall, which would otherwise shorten the age of readings from before it
	s_stallStartNt = 0;
	s_stallEndNt = 0;
}

/*static*/ SensorRegistryEntry* Sensor::getEntryForType(SensorType type) {
	size_t index = getIndex(type);
	// Check that we didn't get garbage
	if (index >= getIndex(SensorType::PlaceholderLast)) {
		return nullptr;
	}

	return &s_sensorRegistry[index];
}

#if EFI_UNIT_TEST
// scary nullable return result thus you probably do not need this in production code
/*static*/ const Sensor* Sensor::getSensorOfType(SensorType type) {
	auto entry = getEntryForType(type);
	return entry ? entry->getSensor() : nullptr;
}
#endif // EFI_UNIT_TEST

/**
 * @returns NotNull: sensor result or UnexpectedCode::Configuration if sensor is not registered
 */
/*static*/ SensorResult Sensor::get(SensorType type) {
	const auto entry = getEntryForType(type);

	// Check if this is a valid sensor entry
	if (!entry) {
		return UnexpectedCode::Configuration;
	}

	return entry->get();
}

/*static*/ SensorResult Sensor::getRate(SensorType type) {
	const auto entry = getEntryForType(type);

	if (!entry) {
		return UnexpectedCode::Configuration;
	}

	// No rate without a valid reading
	auto value = entry->get();
	if (!value) {
		return value;
	}

	if (auto mock = findMockRate(type)) {
		return mock->rate;
	}

	return entry->getRate();
}

/*static*/ float Sensor::getRaw(SensorType type) {
	const auto entry = getEntryForType(type);

	return entry ? entry->getRaw() : 0;
}

/*static*/ bool Sensor::isRedundant(SensorType type) {
	const auto entry = getEntryForType(type);

	return entry ? entry->isRedundant() : false;
}

/*static*/ bool Sensor::hasSensor(SensorType type) {
	const auto entry = getEntryForType(type);

	return entry ? entry->hasSensor() : false;
}

void Sensor::setInvalidMockValue(SensorType type) {
	auto entry = getEntryForType(type);

	if (entry) {
		entry->setInvalidMockValue();
	}
}

/*static*/ void Sensor::setMockValue(SensorType type, float value, bool mockRedundant) {
	auto entry = getEntryForType(type);

	if (entry) {
		entry->setMockValue(value, mockRedundant);
	}
}

/*static*/ void Sensor::setMockRate(SensorType type, float rate) {
	if (type == SensorType::Invalid) {
		return;
	}

	auto m = findMockRate(type);

	if (!m) {
		// Take a free slot
		m = findMockRate(SensorType::Invalid);
	}

	if (!m) {
		firmwareError("Too many mocked sensor rates");
		return;
	}

	m->type = type;
	m->rate = rate;
}

/*static*/ void Sensor::resetMockValue(SensorType type) {
	auto entry = getEntryForType(type);

	if (entry) {
		entry->resetMock();
	}

	resetMockRate(type);
}

/*static*/ void Sensor::resetAllMocks() {
	// Reset all mocks
	for (size_t i = 0; i < efi::size(s_sensorRegistry); i++) {
		s_sensorRegistry[i].resetMock();
	}

	for (auto& m : s_mockRates) {
		m = {};
	}
}

/*static*/ const char* Sensor::getSensorName(SensorType type) {
	return getSensorType(type);
}

/*static*/ efitick_t Sensor::s_stallStartNt = 0;
/*static*/ efitick_t Sensor::s_stallEndNt = 0;

/*static*/ void Sensor::inhibitTimeouts(bool inhibit) {
	bool stalled = s_stallEndNt == stallOngoing;

	if (inhibit && !stalled) {
		// A reader between these two stores judges values from before the previous stall as of that one's start:
		// a window of a couple of instructions, a stall ago
		s_stallEndNt = stallOngoing;
		s_stallStartNt = getTimeNowNt();
	} else if (!inhibit && stalled) {
		s_stallEndNt = getTimeNowNt();
	}
}

// Print information about all sensors
/*static*/ void Sensor::showAllSensorInfo() {
	for (size_t i = 1; i < efi::size(s_sensorRegistry); i++) {
		auto& entry = s_sensorRegistry[i];
		const char* name = getSensorType((SensorType)i);

		entry.showInfo(name);
	}
}

// Print information about a particular sensor
/*static*/ void Sensor::showInfo(SensorType type) {
	auto entry = getEntryForType(type);

	if (entry) {
		entry->showInfo(getSensorName(type));
	}
}

constexpr auto makeSensorNameHashes() {
	std::array<int, static_cast<size_t>(SensorType::PlaceholderLast)> result;

	for (size_t i = 0; i < result.size(); i++) {
		result[i] = djb2lowerCase(getSensorType(static_cast<SensorType>(i)));
	}

	return result;
}

static constexpr auto sensorNameHashes = makeSensorNameHashes();

SensorType findSensorTypeByName(const char* name) {
	auto hash = djb2lowerCase(name);

	for (size_t i = 0; i < sensorNameHashes.size(); i++) {
		if (hash == sensorNameHashes[i]) {
			return static_cast<SensorType>(i);
		}
	}

	return SensorType::Invalid;
}
