/**
 * @file fome_snprintf.cpp
 *
 * Based on ChibiOS's chprintf.c, which is:
 *
 *   ChibiOS - Copyright (C) 2006..2018 Giovanni Di Sirio
 *
 *   Licensed under the Apache License, Version 2.0 (the "License");
 *   you may not use this file except in compliance with the License.
 *   You may obtain a copy of the License at
 *
 *       http://www.apache.org/licenses/LICENSE-2.0
 *
 *   Unless required by applicable law or agreed to in writing, software
 *   distributed under the License is distributed on an "AS IS" BASIS,
 *   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *   See the License for the specific language governing permissions and
 *   limitations under the License.
 *
 *   Concepts and parts of this file have been contributed by Fabio Utzig,
 *   chvprintf() added by Brent Roman.
 *
 * Changed by FOME to write to a buffer instead of a stream, work where long is 64 bits (unit tests), and to behave like
 * the standard snprintf(): most of all, floats are rounded instead of truncated. It avoids double, which the STM32F4's
 * FPU doesn't support.
 */

#include "fome_snprintf.h"

#include <cmath>
#include <cstdint>

namespace {

constexpr int DEFAULT_DECIMALS = 6;
constexpr int MAX_DECIMALS = 9;
// The longest an integer can be: an unsigned long in octal, 3 bits per digit
constexpr size_t MAX_DIGITS = (8 * sizeof(unsigned long) + 2) / 3;
// A float is a sign, the integer part, a dot and the decimals
constexpr size_t MAX_CONVERSION = 1 + MAX_DIGITS + 1 + MAX_DECIMALS;

constexpr float TWO_TO_32 = 4294967296.0f;

class BufferWriter {
public:
	BufferWriter(char* str, size_t size)
		: m_str(str)
		, m_size(size) {}

	void put(char c) {
		// Leave space for the terminator
		if (m_length + 1 < m_size) {
			m_str[m_length] = c;
		}

		m_length++;
	}

	int finish() {
		if (m_size > 0) {
			m_str[m_length < m_size ? m_length : m_size - 1] = '\0';
		}

		return m_length;
	}

private:
	char* const m_str;
	const size_t m_size;
	// Including anything that didn't fit
	size_t m_length = 0;
};

char* writeText(char* p, const char* text) {
	while (*text) {
		*p++ = *text++;
	}

	return p;
}

// Writes at least minDigits digits, and returns the end of what it wrote
char* writeUnsigned(char* p, unsigned long value, unsigned int radix, int minDigits = 1, char letterA = 'a') {
	char digits[MAX_DIGITS];
	int count = 0;

	do {
		unsigned int digit = value % radix;
		digits[count++] = digit < 10 ? '0' + digit : letterA + digit - 10;
		value /= radix;
	} while (value != 0 || count < minDigits);

	while (count > 0) {
		*p++ = digits[--count];
	}

	return p;
}

// value must not be negative, infinite or NaN
char* writeFloat(char* p, float value, int decimals) {
	if (value >= TWO_TO_32) {
		// Nothing we print should be this big
		return writeText(p, "huge");
	}

	if (decimals < 0) {
		decimals = DEFAULT_DECIMALS;
	} else if (decimals > MAX_DECIMALS) {
		decimals = MAX_DECIMALS;
	}

	uint32_t scale = 1;
	for (int i = 0; i < decimals; i++) {
		scale *= 10;
	}

	uint32_t integer = value;
	// In units of 2^-32. Unlike multiplying by the scale as a float, this doesn't round: that comes next.
	uint32_t fraction = (value - integer) * TWO_TO_32;
	uint32_t scaledFraction = ((uint64_t)fraction * scale + (1u << 31)) >> 32;

	if (scaledFraction >= scale) {
		// Rounded up to the next integer. This can't overflow: a float this close to 2^32 has no fraction.
		integer++;
		scaledFraction -= scale;
	}

	p = writeUnsigned(p, integer, 10);
	if (decimals > 0) {
		*p++ = '.';
		p = writeUnsigned(p, scaledFraction, 10, decimals);
	}

	return p;
}

} // namespace

int fomeVsnprintf(char* str, size_t size, const char* fmt, va_list ap) {
	BufferWriter out(str, size);

	while (true) {
		char c = *fmt++;

		if (c == 0) {
			return out.finish();
		}

		if (c != '%') {
			out.put(c);
			continue;
		}

		bool leftAlign = false;
		if (*fmt == '-') {
			fmt++;
			leftAlign = true;
		}

		bool plusSign = false;
		if (*fmt == '+') {
			fmt++;
			plusSign = true;
		}

		char filler = ' ';
		if (*fmt == '0') {
			fmt++;
			// Zeros on the right would change the value
			if (!leftAlign) {
				filler = '0';
			}
		}

		int width = 0;
		if (*fmt == '*') {
			fmt++;
			width = va_arg(ap, int);
		} else {
			while (*fmt >= '0' && *fmt <= '9') {
				width = width * 10 + (*fmt++ - '0');
			}
		}

		// Negative if there isn't one
		int precision = -1;
		if (*fmt == '.') {
			fmt++;
			precision = 0;
			if (*fmt == '*') {
				fmt++;
				precision = va_arg(ap, int);
			} else {
				while (*fmt >= '0' && *fmt <= '9') {
					precision = precision * 10 + (*fmt++ - '0');
				}
			}
		}

		// size_t is the same size as long on everything we build for
		static_assert(sizeof(size_t) == sizeof(long));
		bool isLong = false;
		if (*fmt == 'l' || *fmt == 'z') {
			fmt++;
			isLong = true;
		}

		c = *fmt++;

		// The text to print is from s to p, usually in here
		char conversion[MAX_CONVERSION];
		char* p = conversion;
		const char* s = conversion;
		const char* end = nullptr;

		switch (c) {
			case 0:
				// The format ended in the middle of a conversion
				return out.finish();
			case 'c':
				filler = ' ';
				*p++ = va_arg(ap, int);
				break;
			case 's':
				filler = ' ';
				s = va_arg(ap, const char*);
				if (s == nullptr) {
					s = "(null)";
				}
				end = s;
				// Check the precision first: the text may not be null terminated if it has one
				while ((precision < 0 || end - s < precision) && *end) {
					end++;
				}
				break;
			case 'd':
			case 'i': {
				long value = isLong ? va_arg(ap, long) : va_arg(ap, int);
				if (value < 0) {
					*p++ = '-';
				} else if (plusSign) {
					*p++ = '+';
				}
				// Negated as unsigned, since the most negative long has no positive equivalent
				p = writeUnsigned(p, value < 0 ? -(unsigned long)value : value, 10);
				break;
			}
			case 'f': {
				// C always passes a float as a double
				float value = va_arg(ap, double);
				if (value < 0) {
					*p++ = '-';
					value = -value;
				} else if (plusSign) {
					*p++ = '+';
				}
				if (std::isnan(value)) {
					filler = ' ';
					p = writeText(p, "NaN");
				} else if (std::isinf(value)) {
					filler = ' ';
					p = writeText(p, "inf");
				} else {
					p = writeFloat(p, value, precision);
				}
				break;
			}
			case 'u':
			case 'o':
			case 'x':
			case 'X': {
				unsigned long value = isLong ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
				p = writeUnsigned(p, value, c == 'u' ? 10 : c == 'o' ? 8 : 16, 1, c == 'X' ? 'A' : 'a');
				break;
			}
			case 'p':
				p = writeUnsigned(p, (uintptr_t)va_arg(ap, void*), 16);
				break;
			default:
				// %%, or something unsupported
				*p++ = c;
				break;
		}

		if (end == nullptr) {
			end = p;
		}

		int padding = width - (int)(end - s);

		if (!leftAlign) {
			// The sign goes before any zeros
			if (padding > 0 && filler == '0' && (*s == '-' || *s == '+')) {
				out.put(*s++);
			}

			for (; padding > 0; padding--) {
				out.put(filler);
			}
		}

		while (s < end) {
			out.put(*s++);
		}

		for (; padding > 0; padding--) {
			out.put(filler);
		}
	}
}

int fomeSnprintf(char* str, size_t size, const char* fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	int length = fomeVsnprintf(str, size, fmt, ap);
	va_end(ap);

	return length;
}
