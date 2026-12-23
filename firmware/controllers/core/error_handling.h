/**
 * @file	error_handling.h
 *
 * @date Mar 6, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

#include "obd_error_codes.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * Something is wrong, but we can live with it: some minor sensor is disconnected
 * or something like that
 *
 * see also firmwareError()
 */
bool warning(ObdCode code, const char* fmt, ...)
#if EFI_PROD_CODE
		__attribute__((format(printf, 2, 3)))
#endif
		;

using critical_msg_t = char[ERROR_BUFFER_SIZE];

/**
 * Something really bad had happened - firmware cannot function, we cannot run the engine
 * We definitely use this critical error approach in case of invalid configuration. If user sets a self-contradicting
 * configuration we have to just put a hard stop on this.
 *
 * see also warning()
 */
void firmwareError(ObdCode code, const char* fmt, ...)
#if EFI_PROD_CODE
		__attribute__((format(printf, 2, 3)))
#endif
		;

extern bool hasFirmwareErrorFlag;

#define hasFirmwareError() hasFirmwareErrorFlag

const char* getCriticalErrorMessage();

// The longest the kernel has been locked since the last reset of the max values, see FOME_ON_LOCK_HOOK
uint32_t getMaxLockedDurationUs();

// todo: better place for this shared declaration?
int getRusEfiVersion();

#define efiAssert(code, condition, message, result)                                                                    \
	do {                                                                                                               \
		if (!(condition)) {                                                                                            \
			firmwareError(code, message);                                                                              \
			return result;                                                                                             \
		}                                                                                                              \
	} while (0)
#define efiAssertVoid(code, condition, message)                                                                        \
	do {                                                                                                               \
		if (!(condition)) {                                                                                            \
			firmwareError(code, message);                                                                              \
			return;                                                                                                    \
		}                                                                                                              \
	} while (0)

#if EFI_PROD_CODE
#include <hal.h>

// If there was an error on the last boot, print out information about it now and reset state.
void checkLastBootError();
void logHardFault(uint32_t type, uintptr_t faultAddress, port_extctx* ctx, uint32_t csfr);
#endif // EFI_PROD_CODE

#ifdef __cplusplus
}
#endif /* __cplusplus */

void firmwareError(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
