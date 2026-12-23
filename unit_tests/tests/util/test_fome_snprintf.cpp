#include "pch.h"

#include "datalogging.h"
#include "fome_snprintf.h"

#include <cfloat>
#include <climits>

// Checks the output, and that the returned length matches it
#define EXPECT_FORMAT(expected, ...)                                                                                   \
	do {                                                                                                               \
		char buffer[100];                                                                                              \
		int length = fomeSnprintf(buffer, sizeof(buffer), __VA_ARGS__);                                                \
		EXPECT_STREQ(expected, buffer);                                                                                \
		EXPECT_EQ((int)strlen(expected), length);                                                                      \
	} while (0)

// Checks that it does the same as the standard snprintf()
#define EXPECT_STANDARD(...)                                                                                           \
	do {                                                                                                               \
		char standard[100];                                                                                            \
		snprintf(standard, sizeof(standard), __VA_ARGS__);                                                             \
		EXPECT_FORMAT(standard, __VA_ARGS__);                                                                          \
	} while (0)

TEST(FomeSnprintf, text) {
	EXPECT_FORMAT("", "%s", "");
	EXPECT_FORMAT("hello", "hello");
	EXPECT_FORMAT("50%", "%d%%", 50);
	EXPECT_FORMAT("a [b] c", "a [%c] %s", 'b', "c");
	EXPECT_FORMAT("abc", "%.3s", "abcdef");
	EXPECT_FORMAT("ab", "%.*s", 2, "abcdef");
	EXPECT_FORMAT("[]", "[%.0s]", "abcdef");
	EXPECT_FORMAT("[abc]", "[%.9s]", "abc");
	EXPECT_FORMAT("[  ab]", "[%4.2s]", "abcdef");

	const char* volatile null = nullptr;
	EXPECT_FORMAT("(null)", "%s", null);
}

TEST(FomeSnprintf, precisionLimitsStringRead) {
	// Not null terminated: mustn't read past the precision
	const char text[] = {'a', 'b', 'c'};
	EXPECT_FORMAT("abc", "%.3s", text);
}

TEST(FomeSnprintf, incompleteFormat) {
	// Not literals, so that the compiler doesn't reject them
	for (const char* fmt : {"ab%", "ab%-", "ab%0", "ab%5", "ab%.", "ab%.2", "ab%l"}) {
		char buffer[10];
		EXPECT_EQ(2, fomeSnprintf(buffer, sizeof(buffer), fmt, 0)) << fmt;
		EXPECT_STREQ("ab", buffer) << fmt;
	}
}

TEST(FomeSnprintf, integers) {
	for (int value : {0, 1, 9, 10, 42, 12345, INT_MAX, -1, -42, INT_MIN}) {
		EXPECT_STANDARD("%d %i %u %x %X %o", value, value, value, value, value, value);
		EXPECT_STANDARD("%+d", value);
	}

	// However long a long is
	for (long value : {0l, 1l, -1l, LONG_MAX, LONG_MIN}) {
		EXPECT_STANDARD("%ld %lu %lx %lX %lo", value, value, value, value, value);
		EXPECT_STANDARD("%zu", (size_t)value);
	}

	EXPECT_FORMAT("deadbeef DEADBEEF", "%x %X", 0xDEADBEEF, 0xDEADBEEF);
	EXPECT_FORMAT("1234abcd", "%p", (void*)0x1234ABCD);
}

TEST(FomeSnprintf, padding) {
	for (int width = 0; width < 15; width++) {
		for (int value : {0, 7, -7, 123456, -123456, INT_MIN}) {
			EXPECT_STANDARD("[%*d]", width, value);
			EXPECT_STANDARD("[%-*d]", width, value);
			EXPECT_STANDARD("[%0*d]", width, value);
			EXPECT_STANDARD("[%+*d]", width, value);
			EXPECT_STANDARD("[%+0*d]", width, value);
			EXPECT_STANDARD("[%0*x]", width, value);
		}

		EXPECT_STANDARD("[%*s] [%-*s] [%*c]", width, "abc", width, "abc", width, 'a');
		EXPECT_STANDARD("[%*.2f] [%-*.2f] [%0*.2f]", width, -1.3f, width, -1.3f, width, -1.3f);
	}

	// Widths in the format itself
	EXPECT_FORMAT("[   42] [42   ] [00042] [-0042]", "[%5d] [%-5d] [%05d] [%05d]", 42, 42, 42, -42);

	// 42000 would be wrong. Not a literal, since the compiler warns about it.
	const char* leftAlignedZeros = "[%-05d]";
	EXPECT_FORMAT("[42   ]", leftAlignedZeros, 42);
}

TEST(FomeSnprintf, floats) {
	EXPECT_FORMAT("0.24/239.9320/0.1234", "%.2f/%.4f/%.4f", 0.239f, 239.932f, 0.1234f);
	EXPECT_FORMAT("+1.5 -1.5", "%+.1f %+.1f", 1.5f, -1.5f);

	// No decimals isn't the same as not saying how many
	EXPECT_FORMAT("1800 3.500000", "%.0f %f", 1800.0f, 3.5f);

	// Rounding carries in to the integer part
	EXPECT_FORMAT("2.00 10.0 100", "%.2f %.1f %.0f", 1.999f, 9.96f, 99.7f);

	// Small numbers keep their leading zeros
	EXPECT_FORMAT("0.001 0.00", "%.3f %.2f", 0.001f, 0.001f);

	// No more than 9 decimals
	EXPECT_FORMAT("0.500000000", "%.20f", 0.5f);
}

TEST(FomeSnprintf, floatsPrintAsTyped) {
	// Few decimals are exact as a float: 2.3 is really 2.29999995, which mustn't print as 2.2
	int scale = 1;
	for (int decimals = 0; decimals <= 4; decimals++, scale *= 10) {
		for (int i = 0; i < 200 * scale; i += 1 + scale / 100) {
			char expected[20];
			if (decimals == 0) {
				snprintf(expected, sizeof(expected), "%d", i);
			} else {
				snprintf(expected, sizeof(expected), "%d.%0*d", i / scale, decimals, i % scale);
			}

			char actual[20];
			fomeSnprintf(actual, sizeof(actual), "%.*f", decimals, (float)i / scale);
			ASSERT_STREQ(expected, actual);
		}
	}
}

TEST(FomeSnprintf, floatsMatchStandard) {
	// Every magnitude we can print, with a mantissa that isn't a round number
	for (float value = 1e-6f; value < 4e9f; value *= 1.0371f) {
		double scaled = value;
		for (int decimals = 0; decimals <= 6; decimals++, scaled *= 10) {
			// We round a tie up, but the standard rounds it to even. This is exact: a double has plenty of spare bits.
			if (scaled - floor(scaled) == 0.5) {
				continue;
			}

			EXPECT_STANDARD("%.*f %.*f", decimals, value, decimals, -value);
		}
	}
}

TEST(FomeSnprintf, floatsOutOfRange) {
	EXPECT_FORMAT("NaN - NaN", "%.2f - %.2f", NAN, NAN);
	EXPECT_FORMAT("inf -inf", "%.2f %.2f", INFINITY, -INFINITY);
	EXPECT_FORMAT("[  NaN] [  inf]", "[%05.1f] [%05.1f]", NAN, INFINITY);

	// The biggest float below 2^32, then 2^32 itself
	EXPECT_FORMAT("4294967040.0 huge", "%.1f %.1f", 4294967040.0f, 4294967296.0f);
	EXPECT_FORMAT("huge -huge", "%f %f", FLT_MAX, -FLT_MAX);

	EXPECT_FORMAT("0.000000000", "%.9f", FLT_MIN);
}

TEST(FomeSnprintf, truncates) {
	char buffer[8];
	memset(buffer, 'x', sizeof(buffer));

	// Returns the length it wanted, not what fit
	EXPECT_EQ(10, fomeSnprintf(buffer, 5, "%s", "0123456789"));
	EXPECT_STREQ("0123", buffer);
	// Nothing written past the size given
	EXPECT_EQ('x', buffer[5]);

	// Exactly fits
	EXPECT_EQ(4, fomeSnprintf(buffer, 5, "%d", 4567));
	EXPECT_STREQ("4567", buffer);

	// Only space for the terminator
	EXPECT_EQ(3, fomeSnprintf(buffer, 1, "%s", "abc"));
	EXPECT_STREQ("", buffer);

	// Doesn't touch an empty buffer
	buffer[0] = 'y';
	EXPECT_EQ(3, fomeSnprintf(buffer, 0, "%s", "abc"));
	EXPECT_EQ('y', buffer[0]);
}

TEST(FomeSnprintf, logging) {
	{
		LoggingWithStorage testLogging("test");
		testLogging.appendFloat(1.23, 5);
		testLogging.appendFloat(1.234, 2);
		EXPECT_STREQ("1.230001.23", testLogging.m_buffer);
	}

	{
		LoggingWithStorage testLogging("test");
		testLogging.appendFloat(-1.23, 5);
		EXPECT_STREQ("-1.23000", testLogging.m_buffer);
	}
}
