/**
 *
 * http://www.chibios.com/forum/viewtopic.php?f=8&t=820
 * https://github.com/tegesoft/flash-stm32f407
 *
 * @file    flash_int.c
 * @brief	Lower-level code related to internal flash memory
 */

#include "pch.h"

#if EFI_INTERNAL_FLASH

#include "flash_int.h"
#include <string.h>

// Use bank 2 on H7
#define FLASH_CR ((ctlr) ? FLASH->CR2 : FLASH->CR1)
#define FLASH_SR ((ctlr) ? FLASH->SR2 : FLASH->SR1)
#define FLASH_KEYR ((ctlr) ? FLASH->KEYR2 : FLASH->KEYR1)

// A sector erase takes ~900ms, so it's polled at a leisurely pace
static constexpr sysinterval_t eraseFirstWait = TIME_MS2I(1000);
static constexpr sysinterval_t erasePollInterval = TIME_MS2I(1);
// Programming one 32 byte flash word is much quicker. A tune is over a thousand of them, so a 1ms wait per word made
// writing one take over a second.
static constexpr sysinterval_t writePollInterval = TIME_US2I(100);

// QW bit supercedes the older BSY bit. Sleeps rather than spins, so lower priority threads still run.
void intFlashWait(uint8_t ctlr, sysinterval_t waitFirst, sysinterval_t pollInterval) {
	if (waitFirst != 0) {
		chThdSleep(waitFirst);
	}

	while (FLASH_SR & FLASH_SR_QW) {
		chThdSleep(pollInterval);

		__DSB();
	}
}

flashaddr_t intFlashSectorBegin(flashsector_t sector) {
	flashaddr_t address = FLASH_BASE;
	while (sector > 0) {
		--sector;
		address += flashSectorSize(sector);
	}
	return address;
}

static void intFlashClearErrors(uint8_t ctlr) {
	(ctlr ? FLASH->CCR2 : FLASH->CCR1) = 0xffffffff;
}

static int intFlashCheckErrors(uint8_t ctlr) {
	uint32_t sr = FLASH_SR;

	if (sr & (FLASH_SR_OPERR | FLASH_SR_CRCRDERR)) {
		return FLASH_RETURN_OPERROR;
	}
	if (sr & (FLASH_SR_WRPERR | FLASH_SR_RDPERR | FLASH_SR_RDSERR)) {
		return FLASH_RETURN_WPERROR;
	}
	if (sr & FLASH_SR_STRBERR) {
		return FLASH_RETURN_PPARALLERROR;
	}
	if (sr & (FLASH_SR_PGSERR | FLASH_SR_INCERR)) {
		return FLASH_RETURN_PSEQERROR;
	}
	if (sr & (FLASH_SR_SNECCERR | FLASH_SR_DBECCERR)) {
		return FLASH_RETURN_BAD_FLASH;
	}

	return FLASH_RETURN_SUCCESS;
}

#ifndef EFI_BOOTLOADER
// Everything that can explain a failed erase or write: which error bit fired, and the bank's
// protection state (write protection, PCROP and secure areas), which a WPERROR could come from
static void intFlashDumpState(uint8_t ctlr, const char* what, uint32_t sr) {
	efiPrintf(
			"Flash: %s failed, bank %d SR=0x%08lx CR=0x%08lx OPTSR_CUR=0x%08lx",
			what,
			ctlr ? 2 : 1,
			sr,
			FLASH_CR,
			FLASH->OPTSR_CUR);
	efiPrintf(
			"Flash: bank %d WPSN_CUR=0x%08lx PRAR_CUR=0x%08lx SCAR_CUR=0x%08lx ECC_FA=0x%08lx",
			ctlr ? 2 : 1,
			ctlr ? FLASH->WPSN_CUR2 : FLASH->WPSN_CUR1,
			ctlr ? FLASH->PRAR_CUR2 : FLASH->PRAR_CUR1,
			ctlr ? FLASH->SCAR_CUR2 : FLASH->SCAR_CUR1,
			ctlr ? FLASH->ECC_FA2 : FLASH->ECC_FA1);
}
#endif

/**
 * @brief Unlock the flash memory for write access.
 * @return HAL_SUCCESS  Unlock was successful.
 * @return HAL_FAILED    Unlock failed.
 */
static bool intFlashUnlock(size_t ctlr) {
	/* Check if unlock is really needed */
	if (!(FLASH_CR & FLASH_CR_LOCK)) {
		return HAL_SUCCESS;
	}

	/* Write magic unlock sequence */
	FLASH_KEYR = 0x45670123;
	FLASH_KEYR = 0xCDEF89AB;

	/* Check if unlock was successful */
	if (FLASH_CR & FLASH_CR_LOCK) {
		return HAL_FAILED;
	}
	return HAL_SUCCESS;
}

/**
 * @brief Lock the flash memory for write access.
 */
#define intFlashLock()                                                                                                 \
	{ FLASH_CR |= FLASH_CR_LOCK; }

int intFlashSectorErase(flashsector_t sector) {
	int ret;
	uint8_t sectorRegIdx;

	uint8_t ctlr;

	if (sector >= 8) {
		// Use second bank's controller: convert to sector within the bank
		ctlr = 1;
		sectorRegIdx = sector - 8;
	} else {
		ctlr = 0;
		sectorRegIdx = sector;
	}

#ifndef EFI_BOOTLOADER
	efiPrintf("Flash: erase sector %d bank %d sectorRegIdx %d...", sector, ctlr ? 2 : 1, sectorRegIdx);
	Timer eraseTimer;
	eraseTimer.reset();
#endif

	/* Unlock flash for write access */
	if (intFlashUnlock(ctlr) == HAL_FAILED) {
		return FLASH_RETURN_NO_PERMISSION;
	}

	/* Wait for any busy flags. */
	intFlashWait(ctlr, erasePollInterval, erasePollInterval);

	/* Clearing error status bits.*/
	intFlashClearErrors(ctlr);

	// Reset voltage range & sector number
	FLASH_CR &= ~(FLASH_CR_PSIZE | FLASH_CR_SNB);

	/* Start deletion of sector.
	 * SNB(4:1) is defined as:
	 * 00000 sector 0
	 * 00001 sector 1
	 * ...
	 * 01011 sector 11 (the end of 1st bank, 1Mb border)
	 * 10000 sector 12 (start of 2nd bank)
	 * ...
	 * 11011 sector 23 (the end of 2nd bank, 2Mb border)
	 * others not allowed */
	FLASH_CR |= (FLASH_CR_SER | FLASH_CR_PSIZE_VALUE | (sectorRegIdx << FLASH_CR_SNB_Pos) | FLASH_CR_START);

	/* Wait until it's finished. */
	intFlashWait(ctlr, eraseFirstWait, erasePollInterval);

	/* Sector erase flag does not clear automatically. */
	FLASH_CR &= ~FLASH_CR_SER;

	/* Lock flash again */
	intFlashLock();

	ret = intFlashCheckErrors(ctlr);
	if (ret != FLASH_RETURN_SUCCESS) {
#ifndef EFI_BOOTLOADER
		intFlashDumpState(ctlr, "erase", FLASH_SR);
#endif
		return ret;
	}

	/* Check deleted sector for errors */
	if (intFlashIsErased(intFlashSectorBegin(sector), flashSectorSize(sector)) == FALSE) {
#ifndef EFI_BOOTLOADER
		intFlashDumpState(ctlr, "erase blank check", FLASH_SR);
		flashaddr_t base = intFlashSectorBegin(sector);
		ScopeFlashAccess read(base, flashSectorSize(sector), FlashAccess::Read);
		for (size_t i = 0; i < flashSectorSize(sector); i += sizeof(uint32_t)) {
			uint32_t value = *reinterpret_cast<volatile uint32_t*>(base + i);
			if (value != 0xFFFFFFFF) {
				efiPrintf("Flash: sector %d first non-blank word at 0x%08x: 0x%08lx", sector, base + i, value);
				break;
			}
		}
#endif
		return FLASH_RETURN_BAD_FLASH; /* Sector is not empty despite the erase cycle! */
	}

#ifndef EFI_BOOTLOADER
	efiPrintf("Flash: erase done in %.2f sec", eraseTimer.getElapsedSeconds());
#endif

	/* Successfully deleted sector */
	return FLASH_RETURN_SUCCESS;
}

int intFlashWrite(flashaddr_t address, const char* buffer, size_t size) {
	constexpr size_t flashWordSize = 32;
	if (size == 0) {
		return FLASH_RETURN_SUCCESS;
	}

	if (address % flashWordSize != 0) {
		return FLASH_RETURN_ALIGNERROR;
	}

	if (!buffer || address < FLASH_BASE || address > FLASH_END) {
		return FLASH_RETURN_NO_PERMISSION;
	}

	// A transaction belongs to one bank controller. Validate the range before
	// adding addresses or rounding, including a partial final flash word.
	flashaddr_t bankEnd = address < FLASH_BANK2_BASE ? FLASH_BANK2_BASE - 1 : FLASH_END;
	if (size > bankEnd - address + 1) {
		return FLASH_RETURN_NO_PERMISSION;
	}

#ifndef EFI_BOOTLOADER
	efiPrintf("Flash: write %d bytes at 0x%08x", size, address);
	Timer writeTimer;
	writeTimer.reset();
#endif

	// Select the appropriate controller for this address
	flashsector_t sector = intFlashSectorAt(address);
	uint8_t ctlr = sector >= 8;

	/* Unlock flash for write access */
	if (intFlashUnlock(ctlr) == HAL_FAILED) {
		return FLASH_RETURN_NO_PERMISSION;
	}

	/* Wait for any busy flags */
	intFlashWait(ctlr, writePollInterval, writePollInterval);

	/* Setup parallelism before program */
	FLASH_CR &= ~FLASH_CR_PSIZE_MASK;
	FLASH_CR |= FLASH_CR_PSIZE_VALUE;

	// The tune is behind an MPU region with no access (intFlashInitMpu())
	ScopeFlashAccess readWrite(address, size, FlashAccess::ReadWrite);

	// Programming the bank this code runs from (rewriting the bootloader) stalls every read from it, and so any
	// instruction cache miss, until the flash word is written. Sleeping arms a virtual timer, and a stall in the
	// middle of arming it can outlast the sleep: ChibiOS then finds the deadline already passed and halts
	// ("insufficient delta"). So for that bank each flash word is written and waited for with the kernel locked,
	// spinning: nothing arms a timer while the bank is busy.
	bool runsFromThisBank = ctlr == (SCB->VTOR >= FLASH_BANK2_BASE ? 1 : 0);

	volatile flashdata_t* pWrite = reinterpret_cast<volatile flashdata_t*>(address);
	int result = FLASH_RETURN_SUCCESS;

	while (size) {
		// H7 requires full 256-bit flash words, so pad any small writes
		// with erased data (0xFF)
		flashdata_t flashWord[flashWordSize / sizeof(flashdata_t)];
		memset(flashWord, 0xff, sizeof(flashWord));
		size_t count = size < flashWordSize ? size : flashWordSize;
		memcpy(flashWord, buffer, count);

		intFlashClearErrors(ctlr);

		if (runsFromThisBank) {
			chSysLock();
		}

		/* Enter flash programming mode */
		FLASH_CR |= FLASH_CR_PG;

		// Flush pipelines
		__ISB();
		__DSB();

		// Write 32 bytes
		for (size_t i = 0; i < std::size(flashWord); i++) {
			*pWrite++ = flashWord[i];
		}

		// Flush pipelines
		__ISB();
		__DSB();

		/* Wait for completion */
		if (runsFromThisBank) {
			while (FLASH_SR & FLASH_SR_QW) {
				__DSB();
			}

			chSysUnlock();
		} else {
			intFlashWait(ctlr, writePollInterval, writePollInterval);
		}

		/* Exit flash programming mode */
		FLASH_CR &= ~FLASH_CR_PG;

		// Flush pipelines
		__ISB();
		__DSB();

		result = intFlashCheckErrors(ctlr);
		if (result != FLASH_RETURN_SUCCESS) {
#ifndef EFI_BOOTLOADER
			intFlashDumpState(ctlr, "write", FLASH_SR);
			efiPrintf("Flash: write failed at flash word 0x%08x", reinterpret_cast<uintptr_t>(pWrite) - flashWordSize);
#endif
			break;
		}

		buffer += count;
		size -= count;
	}

	/* Lock flash again */
	intFlashLock();

#ifndef EFI_BOOTLOADER
	efiPrintf("Flash: write done in %.2f sec", writeTimer.getElapsedSeconds());
#endif

	return result;
}

#endif /* EFI_INTERNAL_FLASH */
