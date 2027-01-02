#include "pch.h"

#if EFI_PROD_CODE

#include "dma_buffers.h"
#include "big_buffer.h"

#if defined(STM32F7XX) || defined(STM32H7XX)
#include "mpu_regions.h"
#endif

#if EFI_FILE_LOGGING
#include "mmc_card.h"
#endif

static constexpr size_t nextPowerOf2(size_t v) {
	v--;
	v |= v >> 1;
	v |= v >> 2;
	v |= v >> 4;
	v |= v >> 8;
	v |= v >> 16;
	v++;
	return v;
}

static constexpr uint32_t computeLog2(size_t v) {
	uint32_t r = 0;
	while (v > 1) {
		v >>= 1;
		r++;
	}
	return r;
}

#ifdef STM32H7XX
// The trigger scope's ADC can only write to SRAM4, which stm32_adc_v4.cpp makes non-cacheable
static __attribute__((section(".ram4"))) __attribute__((aligned(8))) uint8_t sram4BigBuffer[BIG_BUFFER_SIZE];
#endif

struct DmaBufferContents {
#ifndef STM32H7XX
	uint8_t bigBuffer[BIG_BUFFER_SIZE];
#endif

#if EFI_FILE_LOGGING
	FATFS fs;
	FIL file;
	SdLogBufferWriter logBuffer;

#if EFI_WIFI
	FIL httpFile;
	alignas(32) uint8_t httpFileIoBuffer[dma_buffers::HTTP_FILE_IO_BUFFER_SIZE];
#endif
#endif

#if EFI_USB_MASS_STORAGE
	uint8_t sdBlockBuffer[MMCSD_BLOCK_SIZE];
#endif

#ifdef EFI_SDC_DEVICE
	alignas(4) uint8_t sdcDriverBuffer[MMCSD_BLOCK_SIZE];
#endif
};

#if defined(STM32F7XX) || defined(STM32H7XX)
// The MPU region covering this needs a power of 2 size, aligned to its size
static constexpr size_t DMA_REGION_SIZE = nextPowerOf2(sizeof(DmaBufferContents));

static struct {
	DmaBufferContents contents;
	uint8_t padding[DMA_REGION_SIZE - sizeof(DmaBufferContents)];
} dmaBufferRegion DMA_BUFFER_MEMORY(DMA_REGION_SIZE);
#else
// No cache and no MPU region, so no padding needed
static struct {
	DmaBufferContents contents;
} dmaBufferRegion;
#endif

namespace dma_buffers {

void initMpu() {
#if defined(STM32F7XX) || defined(STM32H7XX)
	static constexpr uint32_t mpuRasrSize = (computeLog2(DMA_REGION_SIZE) - 1) << 1;

	mpuConfigureRegion(
			MPU_REGION_DMA_BUFFERS,
			&dmaBufferRegion,
			MPU_RASR_ATTR_AP_RW_RW | MPU_RASR_ATTR_NON_CACHEABLE | MPU_RASR_ATTR_S | mpuRasrSize | MPU_RASR_ENABLE);
	mpuEnable(MPU_CTRL_PRIVDEFENA);

	SCB_CleanInvalidateDCache();
#endif
}

uint8_t* bigBuffer() {
#ifdef STM32H7XX
	return sram4BigBuffer;
#else
	return dmaBufferRegion.contents.bigBuffer;
#endif
}

uint8_t* sdCardBlockBuffer() {
#if EFI_USB_MASS_STORAGE
	return dmaBufferRegion.contents.sdBlockBuffer;
#else
	return nullptr;
#endif
}

#ifdef EFI_SDC_DEVICE
uint8_t* sdcDriverBuffer() {
	return dmaBufferRegion.contents.sdcDriverBuffer;
}
#endif

#if EFI_FILE_LOGGING
FATFS* fs() {
	return &dmaBufferRegion.contents.fs;
}

FIL* logFileFd() {
	return &dmaBufferRegion.contents.file;
}

SdLogBufferWriter& logBuffer() {
	return dmaBufferRegion.contents.logBuffer;
}

#if EFI_WIFI
FIL* httpFileFd() {
	return &dmaBufferRegion.contents.httpFile;
}

uint8_t* httpFileIoBuffer() {
	return dmaBufferRegion.contents.httpFileIoBuffer;
}
#endif // EFI_WIFI
#endif // EFI_FILE_LOGGING

} // namespace dma_buffers

#endif // EFI_PROD_CODE
