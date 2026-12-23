/**
 * @file fome_hal_spi.h
 *
 * What fome_hal_spi.c adds to ChibiOS's SPI driver. Transfers themselves use ChibiOS's usual functions.
 */

#pragma once

#include "hal.h"

// For initializing an SPIConfig, between .circular and .ssport: the fields that differ between ChibiOS versions, none
// of which we use.
#if CH_HAL_MAJOR < 9
#define SPI_CONFIG_NO_CALLBACKS .end_cb = NULL
#else
#define SPI_CONFIG_NO_CALLBACKS .slave = false, .data_cb = NULL, .error_cb = NULL
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Resets the SPI peripheral, losing its configuration
void fomeSpiReset(SPIDriver* spi);

#ifdef __cplusplus
}
#endif
