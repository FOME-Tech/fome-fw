/**
 * @file	backup_ram.cpp
 *
 * @date Dec 19, 2017
 */

#include "backup_ram.h"

// STM32 only has 4k bytes of backup SRAM
static_assert(sizeof(BackupSramData) <= 4096);

#ifdef STM32H7XX
// On F4 and F7 this is done by ChibiOS (STM32_BKPRAM_ENABLE). On H7 it only turns on the backup regulator, which powers
// the RAM from the battery (PWR_CR2_BREN in mcuconf.h): its code to enable the RAM itself is commented out.
extern "C" void stm32_backup_ram_init() {
	// Wait for the regulator, but not forever: without it the RAM still works until power is removed
	for (size_t i = 0; i < 1000000 && (PWR->CR2 & PWR_CR2_BRRDY) == 0; i++) {}

	rccEnableBKPRAM(true);
}
#endif // STM32H7XX

extern BackupSramData __backup_sram_addr__;

BackupSramData* getBackupSram() {
	auto data = &__backup_sram_addr__;

	if (data->Cookie != BackupSramData::ExpectedCookie || data->Version != FLASH_DATA_VERSION) {
		// Cookie was invalid or version changed, reset to defaults
		*data = {};
	}

	return data;
}
