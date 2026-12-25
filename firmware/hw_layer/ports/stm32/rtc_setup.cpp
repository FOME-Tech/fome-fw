#include "pch.h"

// This is the only place that sets up the LSE and selects the RTC's clock: fome_stm32_hal_lld.c stops ChibiOS from
// doing either. So it must always leave the RTC with a running clock, as ChibiOS's RTC driver waits forever if it
// hasn't got one.

// STM32_RTCSEL_LSE/LSI is F4/F7
// STM32_RTCSEL_LSE_CK/LSI_CK is H7
#ifndef STM32_RTCSEL_LSE
#define STM32_RTCSEL_LSE STM32_RTCSEL_LSE_CK
#define STM32_RTCSEL_LSI STM32_RTCSEL_LSI_CK
#endif

static_assert(STM32_RTCSEL == STM32_RTCSEL_LSE, "Only the LSE is supported as the RTC's main clock source");
// Started by stm32_clock_init(), after this but before the RTC is used
static_assert(STM32_LSI_ENABLED, "The LSI is the RTC's fallback clock source");

// STM32F4 doesn't have LSEDRV, so ignore it
#ifndef STM32_LSEDRV
#define STM32_LSEDRV 0
#endif

static void enableBackupDomainAccess() {
#if defined(STM32F4XX) || defined(STM32F7XX)
	// PWR has no clock after a reset, and ignores writes until it does. H7's PWR is always on.
	rccEnablePWRInterface(true);
#endif

	// The read makes sure the write has taken effect before RCC->BDCR is used
#ifdef STM32F4XX
	PWR->CR |= PWR_CR_DBP;
	(void)PWR->CR;
#else // not F4
	PWR->CR1 |= PWR_CR1_DBP;
	(void)PWR->CR1;
#endif
}

static bool waitForLse() {
	volatile size_t lseWaitCounter = 0;
	while ((RCC->BDCR & RCC_BDCR_LSERDY) == 0) {
		if (lseWaitCounter++ > FOME_STM32_LSE_WAIT_MAX) {
			return false;
		}
	}

	return true;
}

extern "C" void stm32_rtc_init() {
	enableBackupDomainAccess();

	uint32_t lseMode = STM32_LSEDRV;

#ifdef STM32_LSE_BYPASS
	lseMode |= RCC_BDCR_LSEBYP;
#endif

	// Expect LSE configured, enabled, RTC configured, enabled, and LSE ready
	uint32_t bdcrExpected = lseMode | RCC_BDCR_LSEON | STM32_RTCSEL_LSE | RCC_BDCR_RTCEN | RCC_BDCR_LSERDY;

	if (RCC->BDCR == bdcrExpected) {
		// Already configured correctly, nothing to do.
		return;
	}

	// Reset backup domain: the RTC clock source can only be selected once after a reset.
	// If we fell back to the LSI last time, this is what gives the LSE another chance.
	RCC->BDCR = RCC_BDCR_BDRST;
	RCC->BDCR = 0;

	// Enable LSE, after setting its mode
	RCC->BDCR |= lseMode;
	RCC->BDCR |= RCC_BDCR_LSEON;

	// If the crystal is missing or dead use the LSI: the time won't be accurate or kept while powered off, but the ECU
	// has to boot.
	RCC->BDCR |= waitForLse() ? STM32_RTCSEL_LSE : STM32_RTCSEL_LSI;
	RCC->BDCR |= RCC_BDCR_RTCEN;
}
