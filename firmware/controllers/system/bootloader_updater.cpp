#include "pch.h"

#include "bootloader_updater.h"
#include "crc_accelerator.h"

#if EFI_USE_OPENBLT && CORTEX_MODEL == 7
#include "flash_int.h"

// This header is generated during the build from the checksummed bootloader binary
#include "bootloader_image.h"

static const size_t checksumOffset = 0x1C;

static uint32_t getStoredCrc(const uint8_t* image) {
	return *reinterpret_cast<const uint32_t*>(image + checksumOffset);
}

// What this boot's flashBootloader() did, for printBootloaderInfo()
static const char* updateResult = "not run";

static void flashBootloader() {
	// Verify the embedded image has a valid integrity check before we trust it
	if (!checkFirmwareImageIntegrity(reinterpret_cast<uintptr_t>(bootloader_image))) {
		efiPrintf("Bootloader update: embedded image integrity check FAILED, aborting");
		updateResult = "failed: embedded image corrupt";
		return;
	}

	uint32_t embeddedCrc = getStoredCrc(bootloader_image);
	uint32_t flashCrc = getStoredCrc(reinterpret_cast<const uint8_t*>(FLASH_BASE));
	bool currentBootloaderValid = checkFirmwareImageIntegrity(FLASH_BASE);

	if (currentBootloaderValid && embeddedCrc == flashCrc) {
		efiPrintf("Bootloader is up to date (CRC 0x%08x)", (unsigned int)flashCrc);

		// Bootloader is valid, but make sure boot address points to it
		if (getBootAddress() != FLASH_BASE) {
			efiPrintf("Boot address was 0x%08x, correcting to bootloader", (unsigned int)getBootAddress());
			postBootloaderUpdate();
		}

		updateResult = "up to date";
		return;
	}

	if (!currentBootloaderValid) {
		efiPrintf("Bootloader update: current bootloader is CORRUPT, updating...");
	} else {
		efiPrintf(
				"Bootloader update: CRC mismatch (flash 0x%08x, embedded 0x%08x), updating...",
				(unsigned int)flashCrc,
				(unsigned int)embeddedCrc);
	}

	// Set boot address to firmware so MCU stays bootable during the update
	preBootloaderUpdate();

	// Erase the bootloader flash sector(s)
	int eraseResult = intFlashErase(FLASH_BASE, bootloader_image_len);
	if (eraseResult != FLASH_RETURN_SUCCESS) {
		efiPrintf("Bootloader update: erase FAILED (%d)", eraseResult);
		updateResult = "failed: erase";
		// Boot address stays at firmware - MCU is still bootable
		return;
	}

	// Write the embedded bootloader image
	int writeResult = intFlashWrite(FLASH_BASE, reinterpret_cast<const char*>(bootloader_image), bootloader_image_len);
	if (writeResult != FLASH_RETURN_SUCCESS) {
		efiPrintf("Bootloader update: write FAILED (%d)", writeResult);
		updateResult = "failed: write";
		// Boot address stays at firmware - MCU is still bootable
		return;
	}

	// Verify the written data matches
	if (!intFlashCompare(FLASH_BASE, reinterpret_cast<const char*>(bootloader_image), bootloader_image_len)) {
		efiPrintf("Bootloader update: verify FAILED - data mismatch after write");
		updateResult = "failed: verify";
		// Boot address stays at firmware - MCU is still bootable
		return;
	}

	// Verify the written image passes integrity check
	if (!checkFirmwareImageIntegrity(FLASH_BASE)) {
		efiPrintf("Bootloader update: verify FAILED - integrity check failed after write");
		updateResult = "failed: integrity";
		// Boot address stays at firmware - MCU is still bootable
		return;
	}

	// Success - restore boot address to bootloader
	postBootloaderUpdate();
	efiPrintf("Bootloader update: SUCCESS (new CRC 0x%08x)", (unsigned int)embeddedCrc);
	updateResult = "updated";
}

// One line for HW CI (proteus/BootloaderUpdateTest): what this boot's update did, and the state it left
static void printBootloaderInfo() {
	efiPrintf(
			"Bootloader info: update %s, intact %d, CRC 0x%08x, embedded CRC 0x%08x, boot address 0x%08x",
			updateResult,
			checkFirmwareImageIntegrity(FLASH_BASE) ? 1 : 0,
			(unsigned int)getStoredCrc(reinterpret_cast<const uint8_t*>(FLASH_BASE)),
			(unsigned int)getStoredCrc(bootloader_image),
			(unsigned int)getBootAddress());
}
#endif // EFI_USE_OPENBLT && CORTEX_MODEL == 7

void updateBootloader() {
#if CORTEX_MODEL == 7
	efiPrintf("Current boot address: 0x%08x", (unsigned int)getBootAddress());
#endif

	// Bootloader always lives in the first page of flash - FLASH_BASE
	if (checkFirmwareImageIntegrity(FLASH_BASE)) {
		efiPrintf("Bootloader integrity check OK!");
	} else {
		efiPrintf("Bootloader integrity check failed - here be dragons!");
	}

	// Check our own firmware image too - not much we can do, but good to know
	if (checkFirmwareImageIntegrity(SCB->VTOR)) {
		efiPrintf("Firmware integrity check OK!");
	} else {
		efiPrintf("Firmware integrity check failed!");
	}

#if EFI_USE_OPENBLT && CORTEX_MODEL == 7
	flashBootloader();
	addConsoleAction("bootloaderinfo", printBootloaderInfo);
#endif
}
