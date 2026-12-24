/**
 * @file dma_buffers.h
 *
 * Combined DMA-safe memory region for all buffers that need cache-coherent
 * access on Cortex-M7 (SD card, big buffer, USB MSD block buffer).
 */

#pragma once

#if EFI_PROD_CODE

#if EFI_FILE_LOGGING
#include "ff.h"

struct SdLogBufferWriter;
#endif // EFI_FILE_LOGGING

namespace dma_buffers {

void initMpu();
uint8_t* bigBuffer();
uint8_t* sdCardBlockBuffer();

#ifdef EFI_SDC_DEVICE
// For ChibiOS's SDC driver to use internally, see mmc_card_attach.cpp
uint8_t* sdcDriverBuffer();
#endif

#if EFI_FILE_LOGGING
FATFS* fs();
FIL* logFileFd();
SdLogBufferWriter& logBuffer();

#if EFI_WIFI
FIL* httpFileFd();
uint8_t* httpFileIoBuffer();
static constexpr size_t HTTP_FILE_IO_BUFFER_SIZE = 4200;
#endif // EFI_WIFI
#endif // EFI_FILE_LOGGING

} // namespace dma_buffers

#endif // EFI_PROD_CODE
