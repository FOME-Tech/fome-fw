#include "hal.h"

#include "bootloader_handoff.h"

/*
 * OpenBLT starts the firmware by jumping to it rather than through a reset, so the firmware inherits
 * whatever the bootloader left running. Bootloaders in the field are built from many versions of this
 * code, so rather than tracking what each one leaves behind, put back the reset state of everything
 * that can raise an interrupt or write to memory. On a real reset all of this is a no-op.
 *
 * Interrupts stay masked (PRIMASK, set by both the bootloader and crt0) until chSysInit(), so nothing
 * here can fire while we clean up.
 */

static void resetCore(void) {
	// A bootloader built with a periodic SysTick (all of them before the switch to tickless) leaves it
	// firing at 1kHz: this firmware has no SysTick handler, so the first tick after interrupts are
	// unmasked hangs it in the unhandled exception loop
	SysTick->CTRL = 0;
	SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;

	// No vector enabled or pending: each driver enables its own as it starts
	for (size_t i = 0; i < sizeof(NVIC->ICER) / sizeof(NVIC->ICER[0]); i++) {
		NVIC->ICER[i] = 0xFFFFFFFF;
		NVIC->ICPR[i] = 0xFFFFFFFF;
	}
}

// The same set of peripheral resets as ChibiOS's hal_lld_init(), which repeats them later on. Doing it
// here as well stops any DMA the bootloader left running before crt0 initializes RAM, which DMA could
// otherwise write over.
static void resetPeripherals(void) {
	// Not reset, on any family: GPIO, since board.c reconfigures every pin straight after this
#if defined(STM32H7XX)
	rccResetAHB1(~0);
	rccResetAHB2(~0);
	// FMC as in ChibiOS. Bit 31 was CPURST on rev V silicon.
	rccResetAHB3(~(RCC_AHB3RSTR_FMCRST | 0x80000000U));
	rccResetAHB4(~STM32_GPIO_EN_MASK);
	rccResetAPB1L(~0);
	rccResetAPB1H(~0);
	rccResetAPB2(~0);
	rccResetAPB3(~0);
	// SYSCFG holds the overdrive enable needed for VOS0, and we're still running on the bootloader's
	// clocks. ChibiOS resets it once the firmware has set its own clocks.
	rccResetAPB4(~RCC_APB4RSTR_SYSCFGRST);
#elif defined(STM32F4XX) || defined(STM32F7XX)
	rccResetAHB1(~STM32_GPIO_EN_MASK);
#if !defined(STM32F410xx)
	rccResetAHB2(~0);
#endif
	// AHB3 (FMC, QSPI) is skipped, as in ChibiOS.
	// PWR holds the voltage scaling (and overdrive on F7) that the bootloader's clocks depend on.
	rccResetAPB1(~RCC_APB1RSTR_PWRRST);
	rccResetAPB2(~0);
#else
#error "bootloader_handoff.c: unsupported STM32 family"
#endif
}

// EXTI has no RCC reset, so put back its reset state by hand: no edge selected, so nothing can become
// pending, and nothing pending already.
static void resetExti(void) {
#if defined(STM32H7XX)
	EXTI->RTSR1 = 0;
	EXTI->FTSR1 = 0;
	EXTI->RTSR2 = 0;
	EXTI->FTSR2 = 0;
	EXTI->RTSR3 = 0;
	EXTI->FTSR3 = 0;

	EXTI_D1->EMR1 = 0;
	EXTI_D1->EMR2 = 0;
	EXTI_D1->EMR3 = 0;

	// Mask the GPIO lines. The rest of IMR1-3 cover direct lines from peripherals and are unmasked
	// out of reset, so leave them.
	EXTI_D1->IMR1 &= ~0xFFFFU;

	// Pending bits are write-1-to-clear
	EXTI_D1->PR1 = EXTI_D1->PR1;
	EXTI_D1->PR2 = EXTI_D1->PR2;
	EXTI_D1->PR3 = EXTI_D1->PR3;
#else
	EXTI->IMR = 0;
	EXTI->EMR = 0;
	EXTI->RTSR = 0;
	EXTI->FTSR = 0;

	// Pending bits are write-1-to-clear
	EXTI->PR = EXTI->PR;
#endif
}

// RCC's own clock interrupts (oscillator/PLL ready, clock security) are in no reset register either
static void resetRccInterrupts(void) {
#if defined(STM32H7XX)
	RCC->CIER = 0;
	RCC->CICR = RCC->CIFR;
#else
	// Writing CIR clears the enables (bits 8-15), and the clear bits (16-23) line up with the flags (0-7)
	RCC->CIR = (RCC->CIR & 0xFFU) << 16;
#endif
}

void resetBootloaderHandoff(void) {
	resetCore();
	resetPeripherals();
	resetExti();
	resetRccInterrupts();

	__DSB();
	__ISB();
}
