/**
 * @file error_handling.cpp
 *
 * @date Apr 1, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#include "backup_ram.h"

#include "malfunction_central.h"

static critical_msg_t warningBuffer;
static critical_msg_t criticalErrorMessageBuffer;

bool hasFirmwareErrorFlag = false;

const char* dbg_panic_file;
int dbg_panic_line;

const char* getCriticalErrorMessage() {
	return criticalErrorMessageBuffer;
}

#if EFI_PROD_CODE
void checkLastBootError() {
	auto sramState = getBackupSram();

	switch (sramState->Err.Cookie) {
		case ErrorCookie::FirmwareError:
			efiPrintf("Last boot had firmware error: %s", sramState->Err.ErrorString);
			break;
		case ErrorCookie::HardFault: {
			efiPrintf(
					"Last boot had hard fault type: %x addr: %x CSFR: %x",
					(unsigned int)sramState->Err.FaultType,
					(unsigned int)sramState->Err.FaultAddress,
					(unsigned int)sramState->Err.Csfr);

			// Print out the context as a sequence of uintptr
			uintptr_t* data = reinterpret_cast<uintptr_t*>(&sramState->Err.FaultCtx);
			for (size_t i = 0; i < sizeof(port_extctx) / sizeof(uintptr_t); i++) {
				efiPrintf("Fault ctx %d: %x", i, data[i]);
			}

			break;
		}
		default:
			// No cookie stored or invalid cookie (ie, backup RAM contains random garbage)
			break;
	}

	// Reset cookie so we don't print it again.
	sramState->Err.Cookie = ErrorCookie::None;

	if (sramState->Err.BootCountCookie != 0xdeadbeef) {
		sramState->Err.BootCountCookie = 0xdeadbeef;
		sramState->Err.BootCount = 0;
	}

	efiPrintf("Power cycle count: %lu", sramState->Err.BootCount);
	sramState->Err.BootCount++;
}

void logHardFault(uint32_t type, uintptr_t faultAddress, port_extctx* ctx, uint32_t csfr) {
	auto sramState = getBackupSram();
	sramState->Err.Cookie = ErrorCookie::HardFault;
	sramState->Err.FaultType = type;
	sramState->Err.FaultAddress = faultAddress;
	sramState->Err.Csfr = csfr;
	sramState->Err.FaultCtx = *ctx;
}
#endif /* EFI_PROD_CODE */

#if EFI_SIMULATOR || EFI_PROD_CODE

void chDbgPanic3(const char* msg, const char* file, int line) {
#if EFI_PROD_CODE
	// Attempt to break in to the debugger, if attached
	__asm volatile("BKPT #0\n");
#endif

	if (hasOsPanicError()) {
		return;
	}

	dbg_panic_file = file;
	dbg_panic_line = line;
#if CH_DBG_SYSTEM_STATE_CHECK
	ch0.dbg.panic_msg = msg;
#endif /* CH_DBG_SYSTEM_STATE_CHECK */

#if !EFI_PROD_CODE
	printf("chDbgPanic3 %s %s%d", msg, file, line);
	exit(-1);
#else // EFI_PROD_CODE

	firmwareError("assert fail %s %s:%d", msg, file, line);

	// If on the main thread, longjmp back to the init process so we can keep USB alive
	if (chThdGetSelfX()->threadId == 0) {
		// Force unlock, since we may be throwing-under-lock
		chSysUnconditionalUnlock();

		// there was a port_disable in chSysHalt, reenable interrupts so USB works
		port_enable();

		__NO_RETURN void onAssertionFailure();
		onAssertionFailure();
	} else {
		// Not the main thread.
		// All hope is now lost.

		// Reboot!
		NVIC_SystemReset();
	}

#endif // EFI_PROD_CODE
}

#else
WarningCodeState unitTestWarningCodeState;

#endif /* EFI_SIMULATOR || EFI_PROD_CODE */

/**
 * ObdCode::OBD_PCM_Processor_Fault is the general error code for now
 *
 * @returns TRUE in case there were warnings recently
 */
bool warning(ObdCode code, const char* fmt, ...) {
	if (hasFirmwareErrorFlag) {
		return true;
	}

#if EFI_SIMULATOR || EFI_PROD_CODE
	// we just had this same warning, let's not spam
	if (engine->engineState.warnings.isWarningNow(code)) {
		return true;
	}

	engine->engineState.warnings.addWarningCode(code);

	va_list ap;
	va_start(ap, fmt);
	fomeVsnprintf(warningBuffer, sizeof(warningBuffer), fmt, ap);
	va_end(ap);

	efiPrintf("WARNING: %s", warningBuffer);
#else
	// todo: we need access to 'engine' here so that we can migrate to real 'engine->engineState.warnings'
	unitTestWarningCodeState.addWarningCode(code);
	printf("unit_test_warning: ");
	va_list ap;
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	printf("\r\n");

#endif /* EFI_SIMULATOR || EFI_PROD_CODE */
	return false;
}

// For FOME_ON_LOCK_HOOK and FOME_ON_UNLOCK_HOOK in chconf_common.h: the longest the kernel has been locked, in CPU
// cycles
uint32_t lastLockTime;
uint32_t maxLockedDuration = 0;

uint32_t getMaxLockedDurationUs() {
#if EFI_PROD_CODE
	return maxLockedDuration / (STM32_SYSCLK / 1000000);
#else
	// The simulator's counter isn't in CPU cycles
	return 0;
#endif
}

#if EFI_SIMULATOR || EFI_UNIT_TEST
#include <stdexcept>
#endif

static void vfirmwareError(ObdCode code, const char* fmt, va_list ap) {
#if EFI_PROD_CODE
	if (hasFirmwareErrorFlag) {
		return;
	}

	hasFirmwareErrorFlag = true;

	getLimpManager()->fatalError();
	engine->engineState.warnings.addWarningCode(code);
#ifdef EFI_PRINT_ERRORS_AS_WARNINGS
	fomeVsnprintf(warningBuffer, sizeof(warningBuffer), fmt, ap);
#endif
	enginePins.errorLedPin.setValue(1);
	turnAllPinsOff();
	enginePins.communicationLedPin.setValue(1);
	setError(true, code);

	if (indexOf(fmt, '%') == -1) {
		/**
		 * in case of simple error message let's reduce stack usage
		 * fomeVsnprintf could cause an overflow if we're already low
		 */
		strncpy((char*)criticalErrorMessageBuffer, fmt, sizeof(criticalErrorMessageBuffer) - 1);
		criticalErrorMessageBuffer[sizeof(criticalErrorMessageBuffer) - 1] = 0; // just to be sure
	} else {
		fomeVsnprintf(criticalErrorMessageBuffer, sizeof(criticalErrorMessageBuffer), fmt, ap);
	}

	int errorMessageSize = strlen((char*)criticalErrorMessageBuffer);
	static char versionBuffer[32];
	fomeSnprintf(versionBuffer, sizeof(versionBuffer), " %d@%s", getRusEfiVersion(), FIRMWARE_ID);

	if (errorMessageSize + strlen(versionBuffer) < sizeof(criticalErrorMessageBuffer)) {
		strcpy((char*)(criticalErrorMessageBuffer) + errorMessageSize, versionBuffer);
	}

	auto sramState = getBackupSram();
	if (sramState != nullptr) {
		strncpy(sramState->Err.ErrorString, criticalErrorMessageBuffer, efi::size(sramState->Err.ErrorString));
		sramState->Err.Cookie = ErrorCookie::FirmwareError;
	}
#else

	char errorBuffer[200];

	vsnprintf(errorBuffer, sizeof(errorBuffer), fmt, ap);

	printf("\x1B[31m>>>>>>>>>> firmwareError [%s]\r\n\x1B[0m\r\n", errorBuffer);

#if EFI_SIMULATOR || EFI_UNIT_TEST
	throw std::logic_error(errorBuffer);
#endif /* EFI_SIMULATOR */
#endif
}

void firmwareError(ObdCode code, const char* fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vfirmwareError(code, fmt, ap);
	va_end(ap);
}

void firmwareError(const char* fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vfirmwareError(ObdCode::OBD_PCM_Processor_Fault, fmt, ap);
	va_end(ap);
}
