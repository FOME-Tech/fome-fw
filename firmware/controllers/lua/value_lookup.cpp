// Find settings and output channels by name, for Lua getCalibration(), setCalibration() and getOutput(), and the
// console get command. The generated tables say where each one is and how it's stored; this reads and writes them.

#include "pch.h"
#include "value_lookup.h"
#include "live_data.h"

#include <algorithm>
#include <cstring>

const ValueLookup* findValueLookup(const ValueLookup* table, size_t count, const char* name) {
	int32_t hash = djb2lowerCase(name);

	const ValueLookup* end = table + count;
	const ValueLookup* found =
			std::lower_bound(table, end, hash, [](const ValueLookup& lookup, int32_t h) { return lookup.hash < h; });

	return (found != end && found->hash == hash) ? found : nullptr;
}

template <typename T>
static T readAs(const uint8_t* ptr) {
	T value;
	memcpy(&value, ptr, sizeof(value));
	return value;
}

template <typename T>
static void writeAs(uint8_t* ptr, T value) {
	memcpy(ptr, &value, sizeof(value));
}

// --- Settings ---

#include "value_lookup_generated.cpp"

static uint8_t* getConfigBytes(uint16_t offset) {
	return reinterpret_cast<uint8_t*>(config) + offset;
}

expected<float> getConfigValueByName(const char* name) {
	const ValueLookup* lookup = findValueLookup(configLookups, efi::size(configLookups), name);
	if (!lookup) {
		return unexpected;
	}

	const uint8_t* ptr = getConfigBytes(lookup->offset);

	float raw;
	switch (lookup->type) {
		case ValueLookup::Type::U08:
			raw = readAs<uint8_t>(ptr);
			break;
		case ValueLookup::Type::S08:
			raw = readAs<int8_t>(ptr);
			break;
		case ValueLookup::Type::U16:
			raw = readAs<uint16_t>(ptr);
			break;
		case ValueLookup::Type::S16:
			raw = readAs<int16_t>(ptr);
			break;
		case ValueLookup::Type::U32:
			raw = readAs<uint32_t>(ptr);
			break;
		case ValueLookup::Type::S32:
			raw = readAs<int32_t>(ptr);
			break;
		case ValueLookup::Type::F32:
			return readAs<float>(ptr);
		case ValueLookup::Type::Bit:
			return (readAs<uint32_t>(ptr) >> lookup->extra) & 1;
		default:
			return unexpected;
	}

	// The same as reading a scaled_channel
	const ValueLookupScale& scale = configLookupScales[lookup->extra];
	return raw * (float(scale.div) / scale.mul);
}

// A scaled field rounds to its nearest step, the same as assigning to a scaled_channel. A plain integer field is
// truncated, as it always has been.
template <typename T>
static void writeInteger(uint8_t* ptr, float value, const ValueLookup& lookup) {
	const ValueLookupScale& scale = configLookupScales[lookup.extra];

	T raw;
	if (scale.mul == 1 && scale.div == 1) {
		raw = static_cast<T>(static_cast<int>(value));
	} else {
		raw = static_cast<T>(std::roundf(value * float(scale.mul) / scale.div));
	}
	writeAs<T>(ptr, raw);
}

void setConfigValueByName(const char* name, float value) {
	const ValueLookup* lookup = findValueLookup(configLookups, efi::size(configLookups), name);
	if (!lookup) {
		return;
	}

	uint8_t* ptr = getConfigBytes(lookup->offset);

	switch (lookup->type) {
		case ValueLookup::Type::U08:
			writeInteger<uint8_t>(ptr, value, *lookup);
			break;
		case ValueLookup::Type::S08:
			writeInteger<int8_t>(ptr, value, *lookup);
			break;
		case ValueLookup::Type::U16:
			writeInteger<uint16_t>(ptr, value, *lookup);
			break;
		case ValueLookup::Type::S16:
			writeInteger<int16_t>(ptr, value, *lookup);
			break;
		case ValueLookup::Type::U32:
			writeInteger<uint32_t>(ptr, value, *lookup);
			break;
		case ValueLookup::Type::S32:
			writeInteger<int32_t>(ptr, value, *lookup);
			break;
		case ValueLookup::Type::F32:
			writeAs<float>(ptr, value);
			break;
		case ValueLookup::Type::Bit: {
			uint32_t bits = readAs<uint32_t>(ptr);
			uint32_t mask = 1u << lookup->extra;
			bits = (static_cast<int>(value) != 0) ? (bits | mask) : (bits & ~mask);
			writeAs<uint32_t>(ptr, bits);
			break;
		}
		default:
			break;
	}
}

// --- Output channels ---
// Looked up by offset into the same fragmented output channel space that the TunerStudio log uses

static size_t sizeForType(ValueLookup::Type type) {
	switch (type) {
		case ValueLookup::Type::U08:
		case ValueLookup::Type::S08:
			return 1;
		case ValueLookup::Type::U16:
		case ValueLookup::Type::S16:
			return 2;
		default:
			// U32, S32, F32, Bit
			return 4;
	}
}

expected<float> getOutputValueByName(const char* name) {
	const ValueLookup* lookup = findValueLookup(outputLookups, outputLookupCount, name);
	if (!lookup) {
		return unexpected;
	}

	uint8_t* ptr = nullptr;
	getRangePtr(&ptr, getLiveDataFragments(), lookup->offset, sizeForType(lookup->type));

	if (!ptr) {
		return 0;
	}

	float raw;
	switch (lookup->type) {
		case ValueLookup::Type::U08:
			raw = readAs<uint8_t>(ptr);
			break;
		case ValueLookup::Type::S08:
			raw = readAs<int8_t>(ptr);
			break;
		case ValueLookup::Type::U16:
			raw = readAs<uint16_t>(ptr);
			break;
		case ValueLookup::Type::S16:
			raw = readAs<int16_t>(ptr);
			break;
		case ValueLookup::Type::U32:
			raw = readAs<uint32_t>(ptr);
			break;
		case ValueLookup::Type::S32:
			raw = readAs<int32_t>(ptr);
			break;
		case ValueLookup::Type::F32:
			raw = readAs<float>(ptr);
			break;
		case ValueLookup::Type::Bit:
			return (readAs<uint32_t>(ptr) >> lookup->extra) & 1;
		default:
			return 0;
	}

	return raw * outputLookupMultipliers[lookup->extra];
}
