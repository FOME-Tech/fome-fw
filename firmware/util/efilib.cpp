/**
 * @file	efilib.cpp
 *
 * We cannot use stdlib because we do not have malloc - so, we have to implement these functions
 *
 * @date Feb 21, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#include <string.h>
#include <math.h>
#include "datalogging.h"

const char* boolToString(bool value) {
	return value ? "Yes" : "No";
}

/**
 *
 * @param precision for example '0.1' for one digit fractional part
 */
float efiRound(float value, float precision) {
	efiAssert(ObdCode::CUSTOM_ERR_ASSERT, precision != 0, "zero precision", NAN);
	float a = round(value / precision);
	return fixNegativeZero(a * precision);
}

char* efiTrim(char* param) {
	while (param[0] == ' ') {
		param++; // that would skip leading spaces
	}
	int len = std::strlen(param);
	while (len > 0 && param[len - 1] == ' ') {
		param[len - 1] = 0;
		len--;
	}
	return param;
}

int indexOf(const char* string, char c) {
	// a standard function for this is strnchr?
	// todo: on the other hand MISRA wants us not to use standard headers
	int len = std::strlen(string);
	for (int i = 0; i < len; i++) {
		if (string[i] == c) {
			return i;
		}
	}
	return -1;
}

static char* ltoa_internal(char* p, uint32_t num, unsigned radix) {
	constexpr int bufferLength = 10;

	char buffer[bufferLength];

	size_t idx = bufferLength - 1;

	// First, we write from right-to-left so that we don't have to compute
	// log(num)/log(radix)
	do {
		auto digit = num % radix;

		// Digits 0-9 -> '0'-'9'
		// Digits 10-15 -> 'a'-'f'
		char c = digit < 10 ? digit + '0' : digit + 'a' - 10;

		// Write this digit in to the buffer
		buffer[idx] = c;
		idx--;
	} while ((num /= radix) != 0);

	idx++;

	// Now, we copy characters in to place in the final buffer
	while (idx < bufferLength) {
		*p++ = buffer[idx++];
	}

	return p;
}

/**
 * @return pointer at the end zero symbol after the digits
 */
static char* itoa_signed(char* p, int num, unsigned radix) {
	if (num < 0) {
		*p++ = '-';
		char* end = ltoa_internal(p, -num, radix);
		*end = 0;
		return end;
	}
	char* end = ltoa_internal(p, num, radix);
	*end = 0;
	return end;
}

/**
 * Integer to string
 *
 * @return pointer at the end zero symbol after the digits
 */
char* itoa10(char* p, int num) {
	return itoa_signed(p, num, 10);
}

int efiPow10(int param) {
	switch (param) {
		case 0:
			return 1;
		case 1:
			return 10;
		case 2:
			return 100;
		case 3:
			return 1000;
		case 4:
			return 10000;
		case 5:
			return 100000;
		case 6:
			return 1000000;
		case 7:
			return 10000000;
		case 8:
			return 100000000;
		default:
			break;
	}
	return 10 * efiPow10(10 - 1);
}

expected<float> atoff(const char* str) {
	bool isNegative = *str == '-';
	if (*str == '-' || *str == '+') {
		str++;
	}

	float digits = 0;
	float divider = 1;
	bool hasDigits = false;
	bool afterDecimalPoint = false;

	for (; *str != '\0'; str++) {
		if (*str >= '0' && *str <= '9') {
			digits = 10 * digits + (*str - '0');
			hasDigits = true;

			if (afterDecimalPoint) {
				divider *= 10;
			}
		} else if (*str == '.' && !afterDecimalPoint) {
			afterDecimalPoint = true;
		} else {
			return unexpected;
		}
	}

	float result = digits / divider;

	// Far too many digits overflow
	if (!hasDigits || !std::isfinite(result)) {
		return unexpected;
	}

	return isNegative ? -result : result;
}

bool strEqualCaseInsensitive(const char* str1, const char* str2) {
	size_t len1 = strlen(str1);
	size_t len2 = strlen(str2);

	if (len1 != len2) {
		return false;
	}

	for (size_t i = 0; i < len1; i++) {
		if (mytolower(str1[i]) != mytolower(str2[i])) {
			return false;
		}
	}

	return true;
}

bool strEqual(const char* str1, const char* str2) {
	// todo: there must be a standard function?!
	size_t len1 = strlen(str1);
	size_t len2 = strlen(str2);

	if (len1 != len2) {
		return false;
	}

	for (size_t i = 0; i < len1; i++) {
		if (str1[i] != str2[i]) {
			return false;
		}
	}

	return true;
}

float limitRateOfChange(
		float newValue, float oldValue, float incrLimitPerSec, float decrLimitPerSec, float secsPassed) {
	if (newValue >= oldValue) {
		return (incrLimitPerSec <= 0.0f) ? newValue
										 : oldValue + std::min(newValue - oldValue, incrLimitPerSec * secsPassed);
	}

	return (decrLimitPerSec <= 0.0f) ? newValue
									 : oldValue - std::min(oldValue - newValue, decrLimitPerSec * secsPassed);
}

bool isPhaseInRange(float test, float current, float next) {
	bool afterCurrent = test >= current;
	bool beforeNext = test < next;

	if (next > current) {
		// we're not near the end of the cycle, comparison is simple
		// 0            |------------------------|       720
		//            next                    current
		return afterCurrent && beforeNext;
	} else {
		// we're near the end of the cycle so we have to check the wraparound
		// 0 -----------|                        |------ 720
		//            next                    current
		// Check whether test is after current (ie, between current tooth and end of cycle)
		// or if test if before next (ie, between start of cycle and next tooth)
		return afterCurrent || beforeNext;
	}
}
