/**
 * @file fome_stm32_hal_lld.c
 *
 * ChibiOS's STM32 hal_lld.c, unmodified, but leaving the LSE and the RTC clock source alone.
 *
 * rtc_setup.cpp has already set those up, with a timeout and a fallback for boards whose 32kHz crystal is missing or
 * dead. ChibiOS would wait for the LSE forever, and reset the backup domain (losing the time) if the RTC clock source
 * isn't the one it expects.
 *
 * This can't be done in mcuconf.h: ChibiOS refuses to compile with the RTC on the LSE but the LSE disabled.
 */

// Checks the configuration as usual, so the changes below must come after it
#include "hal.h"

#if !defined(STM32_LSE_ENABLED) || !defined(STM32_RTCSEL) || !defined(STM32_RTCSEL_MASK)
#error "ChibiOS's names for the LSE and RTC clock settings have changed, so the overrides below don't work"
#endif

// Don't start the LSE, or wait for it
#undef STM32_LSE_ENABLED
#define STM32_LSE_ENABLED FALSE

// Whatever rtc_setup.cpp selected is the right clock source
#undef STM32_RTCSEL
#define STM32_RTCSEL (RCC->BDCR & STM32_RTCSEL_MASK)

#if defined(STM32F4XX)
#include "hal/ports/STM32/STM32F4xx/hal_lld.c"
#elif defined(STM32F7XX)
#include "hal/ports/STM32/STM32F7xx/hal_lld.c"
#elif defined(STM32H7XX)
#include "hal/ports/STM32/STM32H7xx/hal_lld.c"
#else
#error "fome_stm32_hal_lld.c: unsupported STM32 family"
#endif
