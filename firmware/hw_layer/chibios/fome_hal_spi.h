/**
 * @file fome_hal_spi.h
 *
 * What fome_hal_spi.c adds to ChibiOS's SPI driver. Transfers themselves use ChibiOS's usual functions.
 */

#pragma once

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

// Resets the SPI peripheral, losing its configuration
void fomeSpiReset(SPIDriver* spi);

#ifdef __cplusplus
}
#endif
