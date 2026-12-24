/**
 * @file	mmc_card.cpp
 *
 * @date Dec 28, 2013
 * @author Kot_dnz
 * @author Andrey Belomutskiy, (c) 2012-2020
 *
 */

#include "pch.h"

#if EFI_FILE_LOGGING && EFI_PROD_CODE

#include "mmc_card.h"
#include "dma_buffers.h"

#if HAL_USE_MMC_SPI
// Don't re-read SD card spi device after boot - it could change mid transaction (TS thread could preempt),
// which will cause disaster (usually multiple-unlock of the same mutex in UNLOCK_SD_SPI)
static SPIDriver* mmcSpiDevice = nullptr;

// MMC/SD driver instance.
MMCDriver MMCD1;

// MMC/SD over SPI driver configuration
static MMCConfig mmccfg = {NULL, &mmc_ls_spicfg, &mmc_hs_spicfg};

#define LOCK_SD_SPI spiAcquireBus(mmcSpiDevice)
#define UNLOCK_SD_SPI spiReleaseBus(mmcSpiDevice)

#endif /* HAL_USE_MMC_SPI */

#if HAL_USE_MMC_SPI
/*
 * Attempts to initialize the MMC card.
 * Returns a BaseBlockDevice* corresponding to the SD card if successful, otherwise nullptr.
 */
BaseBlockDevice* initializeMmcBlockDevice() {
#if !EFI_BOOTLOADER
	// Don't try to mount SD card in case of fatal error - hardware may be in an unexpected state
	if (hasFirmwareError()) {
		return nullptr;
	}
#endif // EFI_BOOTLOADER

	mmcSpiDevice = getSdCardSpiDevice();

	if (!isSdCardEnabled() || !mmcSpiDevice) {
		return nullptr;
	}

	// todo: reuse initSpiCs method?
	mmc_hs_spicfg.ssport = mmc_ls_spicfg.ssport = getHwPort("mmc", getSdCardCsPin());
	mmc_hs_spicfg.sspad = mmc_ls_spicfg.sspad = getHwPin("mmc", getSdCardCsPin());
	mmccfg.spip = mmcSpiDevice;

	// Invalid SPI device, abort.
	if (!mmccfg.spip) {
		return nullptr;
	}

	// We think we have everything for the card, let's try to mount it!
#ifdef MMC_BUFFER_SIZE
	// ChibiOS 21.11 wants a buffer for commands and responses. Those are polled, not DMA (see fome_hal_spi.c), so it
	// can be in any RAM.
	static uint8_t mmcBuffer[MMC_BUFFER_SIZE];
	mmcObjectInit(&MMCD1, mmcBuffer);
#else
	mmcObjectInit(&MMCD1);
#endif
	mmcStart(&MMCD1, &mmccfg);

	// Performs the initialization procedure on the inserted card.
	LOCK_SD_SPI;
	if (mmcConnect(&MMCD1) != HAL_SUCCESS) {
		efiPrintf("SD card (SPI) failed to connect");
		UNLOCK_SD_SPI;
		return nullptr;
	}
	// We intentionally never unlock in case of success, we take exclusive access of that spi device for SD use

	return reinterpret_cast<BaseBlockDevice*>(&MMCD1);
}

void stopMmcBlockDevice() {
	mmcDisconnect(&MMCD1); // Brings the driver in a state safe for card removal.
	mmcStop(&MMCD1);	   // Disables the MMC peripheral.
	UNLOCK_SD_SPI;
}
#endif /* HAL_USE_MMC_SPI */

// Some ECUs are wired for SDIO/SDMMC instead of SPI
#ifdef EFI_SDC_DEVICE
static const SDCConfig sdcConfig = {
		.bus_width = SDC_MODE_4BIT,
#if CH_HAL_MAJOR >= 9
		.slowdown = 0,
#endif
};

BaseBlockDevice* initializeMmcBlockDevice() {
	if (!isSdCardEnabled()) {
		return nullptr;
	}

	if (EFI_SDC_DEVICE.state == BLK_READY) {
		return reinterpret_cast<BaseBlockDevice*>(&EFI_SDC_DEVICE);
	}

#if defined(STM32H7XX) && CH_HAL_MAJOR >= 9
	// ChibiOS 21.11 puts the driver's buffer in .nocache, which is SRAM3 on H7. SDMMC1's DMA can't reach that, only AXI
	// SRAM, so it couldn't even connect to a card.
#ifdef EFI_BOOTLOADER
	// Normal RAM is OK here: it's AXI SRAM, and the bootloader doesn't enable the cache
	alignas(4) static uint8_t sdcDriverBuffer[MMCSD_BLOCK_SIZE];
	EFI_SDC_DEVICE.buf = sdcDriverBuffer;
#else
	EFI_SDC_DEVICE.buf = dma_buffers::sdcDriverBuffer();
#endif
#endif

	sdcStart(&EFI_SDC_DEVICE, &sdcConfig);
	if (sdcConnect(&EFI_SDC_DEVICE) != HAL_SUCCESS) {
		efiPrintf("SD card (SDMMC) failed to connect");
		return nullptr;
	}

	return reinterpret_cast<BaseBlockDevice*>(&EFI_SDC_DEVICE);
}

void stopMmcBlockDevice() {
	sdcDisconnect(&EFI_SDC_DEVICE);
	sdcStop(&EFI_SDC_DEVICE);
}

#endif /* EFI_SDC_DEVICE */

#endif // EFI_FILE_LOGGING && EFI_PROD_CODE
