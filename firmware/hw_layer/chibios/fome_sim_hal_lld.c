/**
 * @file fome_sim_hal_lld.c
 *
 * ChibiOS's simulator hal_lld.c, unmodified, with FOME's simulated CAN added to the interrupts it simulates.
 *
 * The idle thread calls _sim_check_for_interrupts() to run any pending "interrupts". ChibiOS's version is renamed out
 * of the way, and replaced with one that calls it, then checks for received CAN frames.
 */

#define _sim_check_for_interrupts chibios_sim_check_for_interrupts

#include "hal.h"

// FOME's patched ChibiOS makes this check itself: leave it to the one below
#define check_can_isr() false

#if defined(_WIN32)
#include "hal/ports/simulator/win32/hal_lld.c"
#else
#include "hal/ports/simulator/posix/hal_lld.c"
#endif

#undef check_can_isr
#undef _sim_check_for_interrupts

void _sim_check_for_interrupts(void);

void _sim_check_for_interrupts(void) {
	chibios_sim_check_for_interrupts();

#if HAL_USE_CAN
	if (check_can_isr()) {
		// Receiving a frame may have woken a thread: switch to it, as at the end of a real interrupt
		chSysLock();
		chSchRescheduleS();
		chSysUnlock();
	}
#endif
}
