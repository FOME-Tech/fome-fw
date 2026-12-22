/*
 * @file value_lookup.h
 *
 * @date Dec 13, 2021
 * @author Andrey Belomutskiy, (c) 2012-2021
 */

#pragma once

#include "log_field.h"

struct plain_get_integer_s {
	const char* token;
	int* value;
};

struct plain_get_short_s {
	const char* token;
	uint16_t* value;
};

struct plain_get_u8_s {
	const char* token;
	uint8_t* value;
};

struct plain_get_float_s {
	const char* token;
	float* value;
};

expected<float> getConfigValueByName(const char* name);
void setConfigValueByName(const char* name, float value);
expected<float> getOutputValueByName(const char* name);

// A setting or output channel that can be found by name. The tables of these are generated
// (value_lookup_generated.cpp, output_lookup_generated.cpp), sorted by hash.
struct ValueLookup {
	enum class Type : uint8_t {
		U08,
		S08,
		U16,
		S16,
		U32,
		S32,
		F32,
		// One bit of the uint32_t at the offset
		Bit,
	};

	// djb2lowerCase() of the name
	int32_t hash;
	// Bytes from the start of persistent_config_s, or of the output channel space
	uint16_t offset;
	Type type;
	// The bit number for Type::Bit, otherwise which of the table's scales applies
	uint8_t extra;
};

static_assert(sizeof(ValueLookup) == 8);

// A setting stored as scaled_channel<T, mul, div>: plain ones are { 1, 1 }
struct ValueLookupScale {
	uint32_t mul;
	uint32_t div;
};

// The entry with this name in a table sorted by hash, or nullptr
const ValueLookup* findValueLookup(const ValueLookup* table, size_t count, const char* name);

// In output_lookup_generated.cpp
extern const float outputLookupMultipliers[];
extern const ValueLookup outputLookups[];
extern const size_t outputLookupCount;

void* hackEngineConfigurationPointer(void* ptr);
