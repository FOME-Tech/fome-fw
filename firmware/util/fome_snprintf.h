/**
 * @file fome_snprintf.h
 *
 * FOME's own small snprintf(), used by the firmware, simulator and unit tests alike.
 *
 * Supports %[-][+][0][width|*][.precision|*][l|z] followed by one of: c, s, d, i, u, o, x, X, p, f and %
 *
 * Differences from the standard snprintf():
 *   - no %e, %g or 64 bit integers (%lld on the ECU): don't use them, the arguments after one are misread
 *   - floats have at most 9 decimals, a tie rounds up, and one of 2^32 or more prints as "huge"
 *   - NaN prints as "NaN", and %p without "0x"
 *   - precision only applies to floats and strings
 */

#pragma once

#include <stdarg.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Always null terminates, unless size is 0. Returns the length of the whole string, even if it didn't all fit.
int fomeSnprintf(char* str, size_t size, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
int fomeVsnprintf(char* str, size_t size, const char* fmt, va_list ap) __attribute__((format(printf, 3, 0)));

#ifdef __cplusplus
}
#endif
