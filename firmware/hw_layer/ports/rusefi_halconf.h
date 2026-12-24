#pragma once

#include "efifeatures.h"
#include "rusefi_generated.h"
#include "thread_priority.h"

// What ChibiOS 21.11 (HAL 9.1) needs in addition to each halconf.h. 20.3 ignores these.
#define _CHIBIOS_HAL_CONF_VER_9_1_
#define HAL_USE_SAFETY FALSE

/*===========================================================================*/
/* Conditional EFI feature settings                                          */
/*===========================================================================*/

// If EFI_CAN_SUPPORT, enable CAN driver
#define HAL_USE_CAN EFI_CAN_SUPPORT

// If EFI_USB_SERIAL, enable USB features
#define HAL_USE_USB EFI_USB_SERIAL
#define HAL_USE_SERIAL_USB EFI_USB_SERIAL

// If EFI_FILE_LOGGING and SDC, enable SDIO/SDMMC driver
#if defined(EFI_SDC_DEVICE) && EFI_FILE_LOGGING
#define HAL_USE_SDC TRUE
#else
#define HAL_USE_SDC FALSE
#endif

// If EFI_FILE_LOGGING but not SDC, use SPI instead
#if !defined(EFI_SDC_DEVICE) && EFI_FILE_LOGGING
#define HAL_USE_MMC_SPI TRUE
#else
#define HAL_USE_MMC_SPI FALSE
#endif

// If USB and File logging, enable USB Mass Storage
#ifndef EFI_USB_MASS_STORAGE
#define EFI_USB_MASS_STORAGE (EFI_FILE_LOGGING && EFI_USB_SERIAL)
#endif // EFI_USB_MASS_STORAGE
#define USB_MSD_LUN_COUNT 2

// only the MSD driver requires USB_USE_WAIT
#define USB_USE_WAIT (EFI_FILE_LOGGING && EFI_USB_SERIAL)

// Ethernet
#define HAL_USE_MAC MODULE_ETHERNET_CONSOLE

/*===========================================================================*/
/* Required rusEFI settings                                                  */
/*===========================================================================*/

// Enable flags
#ifdef EFI_BOOTLOADER
// Disable stuff we don't need in the bootloader
#define HAL_USE_ADC FALSE
#define HAL_USE_GPT FALSE
#else
// We are not the bootloader, enable stuff!
#define HAL_USE_ADC TRUE
#define HAL_USE_GPT TRUE
#endif

#define HAL_USE_PAL TRUE

// Options for individual drivers

// ADC
#define ADC_USE_WAIT TRUE
#define ADC_USE_MUTUAL_EXCLUSION FALSE
#define CAN_USE_SLEEP_MODE FALSE

// CAN
#define CAN_USE_SLEEP_MODE FALSE

// MMC SPI
#define MMC_NICE_WAITING TRUE
// ChibiOS 21.11 only: how long to let the card be busy, the same as what FOME's patch to 20.3 does
#define MMC_IDLE_TIMEOUT_MS 3000
// ChibiOS 21.11 only: mmc_card_attach.cpp already holds the SPI bus for as long as the card is connected
#define MMC_USE_MUTUAL_EXCLUSION FALSE

// PAL
#define PAL_USE_CALLBACKS TRUE

// USB Serial
// Only the bootloader uses ChibiOS's serial-over-USB driver (the firmware has its own, see
// usb_console_direct.cpp). It finishes a receive only on a short packet or a full buffer, and hosts
// don't send a zero-length packet after a write that's an exact multiple of 64 bytes, so with a
// bigger buffer such a write sits unseen and the OpenBLT session times out. One packet per buffer
// makes every packet visible as it arrives.
#define SERIAL_USB_BUFFERS_SIZE 64
#define SERIAL_USB_BUFFERS_NUMBER 2

// USB Mass Storage
// The ini drive is gzip compressed, and decompressing it on the MSD thread needs more stack space
#define USB_MSD_THREAD_WA_SIZE 2048

// SPI
#define SPI_USE_WAIT TRUE
#define SPI_USE_MUTUAL_EXCLUSION TRUE

// Ethernet MAC
#define MAC_USE_ZERO_COPY FALSE
#define MAC_USE_EVENTS TRUE

// RTC initialization
// How long rtc_setup.cpp waits for the LSE before falling back to the LSI, in loops
#define FOME_STM32_LSE_WAIT_MAX 1000000
