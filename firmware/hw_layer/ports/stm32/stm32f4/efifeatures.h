/**
 * @file efifeatures.h
 *
 * @brief In this header we can configure which firmware modules are used.
 *
 * @date Aug 29, 2013
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

#ifndef EFI_LAUNCH_CONTROL
#define EFI_LAUNCH_CONTROL TRUE
#endif

#ifndef EFI_ANTILAG_SYSTEM
#define EFI_ANTILAG_SYSTEM TRUE
#endif

#ifndef EFI_TOOTH_LOGGER
#define EFI_TOOTH_LOGGER TRUE
#endif

#define EFI_TEXT_LOGGING TRUE

// Needs ~9KB of RAM and ~12KB of flash, and the FFT takes a while on an F4: only for boards that have room, which
// turn it on in their board.mk
#ifndef EFI_KNOCK_SPECTRUM
#define EFI_KNOCK_SPECTRUM FALSE
#endif

// Needs hardware support: boards that have it turn it on in their board.mk
#ifndef TRIGGER_SCOPE
#define TRIGGER_SCOPE FALSE
#endif

#ifndef EFI_MC33816
#define EFI_MC33816 TRUE
#endif

#ifndef EFI_HPFP
#define EFI_HPFP TRUE
#endif

#define EFI_ENABLE_CRITICAL_ENGINE_STOP TRUE
#define EFI_ENABLE_ENGINE_WARNING TRUE

/**
 * TunerStudio support.
 */
#ifndef EFI_TUNER_STUDIO
#define EFI_TUNER_STUDIO TRUE
#endif

/**
 * Dev console support.
 */
#ifndef EFI_CLI_SUPPORT
#define EFI_CLI_SUPPORT TRUE
#endif

#ifndef EFI_RTC
#define EFI_RTC TRUE
#endif

#ifndef EFI_ALTERNATOR_CONTROL
#define EFI_ALTERNATOR_CONTROL TRUE
#endif

#ifndef EFI_VVT_PID
#define EFI_VVT_PID TRUE
#endif

#define EFI_SIGNAL_EXECUTOR_SLEEP FALSE
#define EFI_SIGNAL_EXECUTOR_ONE_TIMER TRUE
#define EFI_SIGNAL_EXECUTOR_HW_TIMER FALSE

#define FUEL_MATH_EXTREME_LOGGING FALSE

#ifndef EFI_INTERNAL_FLASH
#define EFI_INTERNAL_FLASH TRUE
#endif

/**
 * Usually you need shaft position input, but maybe you do not need it?
 */
#ifndef EFI_SHAFT_POSITION_INPUT
#define EFI_SHAFT_POSITION_INPUT TRUE
#endif

/**
 * Maybe we are just sniffing what's going on?
 */
#define EFI_ENGINE_CONTROL TRUE

#ifndef BOARD_TLE6240_COUNT
#define BOARD_TLE6240_COUNT 0
#endif

#ifndef BOARD_MC33972_COUNT
#define BOARD_MC33972_COUNT 0
#endif

#ifndef BOARD_TLE8888_COUNT
#define BOARD_TLE8888_COUNT 1
#endif

#ifndef BOARD_DRV8860_COUNT
#define BOARD_DRV8860_COUNT 0
#endif

#ifndef BOARD_MC33810_COUNT
#define BOARD_MC33810_COUNT 0
#endif

#ifndef BOARD_TLE9104_COUNT
#define BOARD_TLE9104_COUNT 0
#endif

#ifndef EFI_MAX_31855
#define EFI_MAX_31855 TRUE
#endif

#define EFI_USE_FAST_ADC TRUE

#ifndef EFI_CAN_SUPPORT
#define EFI_CAN_SUPPORT TRUE
#endif

#ifndef EFI_CAN_SERIAL
#define EFI_CAN_SERIAL TRUE
#endif

#define EFI_WIDEBAND_FIRMWARE_UPDATE TRUE

#ifndef EFI_IDLE_CONTROL
#define EFI_IDLE_CONTROL TRUE
#endif

/**
 * Control the main power relay based on measured ignition voltage (Vbatt)
 */
#ifndef EFI_MAIN_RELAY_CONTROL
#define EFI_MAIN_RELAY_CONTROL FALSE
#endif

#ifndef EFI_VEHICLE_SPEED
#define EFI_VEHICLE_SPEED TRUE
#endif

#ifndef EFI_ENGINE_EMULATOR
#define EFI_ENGINE_EMULATOR TRUE
#endif

#ifndef EFI_EMULATE_POSITION_SENSORS
#define EFI_EMULATE_POSITION_SENSORS TRUE
#endif

/**
 * Do we need file logging (like SD card) logic?
 * See also USE_FATFS
 */
#ifndef EFI_FILE_LOGGING
#define EFI_FILE_LOGGING TRUE
#endif

#ifndef EFI_EMBED_INI_MSD
#define EFI_EMBED_INI_MSD TRUE
#endif

#ifndef EFI_USB_SERIAL
#define EFI_USB_SERIAL TRUE
#endif

#ifndef EFI_USB_SERIAL_DIRECT
#define EFI_USB_SERIAL_DIRECT TRUE
#endif

#define EFI_CONSOLE_USB_DEVICE SDU1

#if defined(EFI_HAS_EXT_SDRAM)
#define ENABLE_PERF_TRACE TRUE
#define LUA_USER_HEAP (1 * 1024 * 1024)
#elif defined(EFI_IS_F42x)
// F42x has more memory, so we can use perf trace (requires ~16k of memory)
#define ENABLE_PERF_TRACE TRUE

#if MODULE_ETHERNET_CONSOLE
// F4 ethernet needs some extra space
#define LUA_USER_HEAP 25000
#else // MODULE_ETHERNET_CONSOLE
#define LUA_USER_HEAP 65000
#endif
#else
// small memory F40x can't fit perf trace
#define ENABLE_PERF_TRACE FALSE

#ifndef LUA_USER_HEAP
#define LUA_USER_HEAP 30000
#endif
#endif

#ifndef EFI_LUA
#define EFI_LUA TRUE
#endif

#ifndef EFI_ENGINE_SNIFFER
#define EFI_ENGINE_SNIFFER TRUE
#endif

#ifndef DL_OUTPUT_BUFFER
#define DL_OUTPUT_BUFFER 6500
#endif

#define EFI_ELECTRONIC_THROTTLE_BODY TRUE

#ifndef EFI_MALFUNCTION_INDICATOR
#define EFI_MALFUNCTION_INDICATOR TRUE
#endif

// todo: most of this should become configurable

// todo: switch to continuous ADC conversion for fast ADC?
#define EFI_INTERNAL_FAST_ADC_GPT &GPTD6

#define EFI_SPI1_AF 5
#define EFI_SPI2_AF 5
#define EFI_SPI3_AF 6
#define EFI_SPI4_AF 5
#define EFI_SPI5_AF 5
#define EFI_SPI6_AF 6

/**
 * Patched version of ChibiOS/RT support extra details in the system error messages
 */
#define EFI_CUSTOM_PANIC_METHOD TRUE

#ifndef LED_CRITICAL_ERROR_BRAIN_PIN
#define LED_CRITICAL_ERROR_BRAIN_PIN Gpio::D14
#endif

#ifndef EFI_STORAGE_INT_FLASH
#define EFI_STORAGE_INT_FLASH TRUE
#endif
