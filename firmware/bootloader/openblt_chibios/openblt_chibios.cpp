#include "pch.h"

extern "C" {
#include "boot.h"
#include "flash.h"
}

void CpuInit() {}
void CopInit() {}

void TimerInit() {}
void TimerReset() {}

void CopService() {}
void TimerUpdate() {}

void DoWifiDisconnect();

extern "C" void __cpu_init() {
	// This overrides the built-in __cpu_init() function
	// We do this to avoid enabling the D/I caches, which
	// we'll immediately have to turn back off when jumping
	// to the main firmware (which will then enable them itself)

#if defined(STM32F7XX) || defined(STM32H7XX)
	// But do invalidate the D cache. Its contents are random after power-up, or whatever the firmware left there after
	// a reset, and ChibiOS's __init_ram_areas() cleans it, which would write all of that to memory.
	SCB_InvalidateDCache();
#endif
}

#if CH_KERNEL_MAJOR < 7
// The same function's name before ChibiOS 21.11
extern "C" void __core_init() {}
#endif

void AssertFailure(blt_char* file, blt_int32u line) {
	/* hang the software so that it requires a hard reset */
	for (;;) {
		/* keep servicing the watchdog so that this one does not cause a reset */
		CopService();
	}
} /*** end of AssertFailure ***/

blt_int32u TimerGet() {
	return 0;
}

void CpuMemCopy(blt_addr dest, blt_addr src, blt_int16u len) {
	memcpy((void*)dest, (void*)src, len);
}

/** \brief Pointer to the user program's reset vector. */
#define CPU_USER_PROGRAM_STARTADDR_PTR ((blt_addr)(NvmGetUserProgBaseAddress() + 0x00000004))
/** \brief Pointer to the user program's vector table. */
#define CPU_USER_PROGRAM_VECTABLE_OFFSET ((blt_int32u)NvmGetUserProgBaseAddress())

// Set once BootInit() returns. Before that, the only caller is the backdoor check at boot, which
// runs before any peripheral (USB, WiFi, SD) has been started.
static bool s_bootInitDone = false;

void markBootInitDone() {
	s_bootInitDone = true;
}

void CpuStartUserProgram() {
	void (*pProgResetHandler)(void);

	/* check if a user program is present by verifying the checksum */
	if (NvmVerifyChecksum() == BLT_FALSE) {
#if (BOOT_COM_DEFERRED_INIT_ENABLE > 0) && (BOOT_COM_ENABLE > 0)
		/* bootloader will stay active so perform deferred initialization to make sure
		 * the communication interface that were not yet initialized are now initialized.
		 * this is needed to make sure firmware updates via these communication interfaces
		 * will be possible.
		 */
		ComDeferredInit();
#endif
		/* not a valid user program so it cannot be started */
		return;
	}
#if (BOOT_CPU_USER_PROGRAM_START_HOOK > 0)
	/* invoke callback */
	if (CpuUserProgramStartHook() == BLT_FALSE) {
#if (BOOT_COM_DEFERRED_INIT_ENABLE > 0) && (BOOT_COM_ENABLE > 0)
		/* bootloader will stay active so perform deferred initialization to make sure
		 * the communication interface that were not yet initialized are now initialized.
		 * this is needed to make sure firmware updates via these communication interfaces
		 * will be possible.
		 */
		ComDeferredInit();
#endif
		/* callback requests the user program to not be started */
		return;
	}
#endif
#if (BOOT_COM_ENABLE > 0)
	/* release the communication interface */
	ComFree();
#endif
#if EFI_WIFI
	DoWifiDisconnect();
#endif

	if (s_bootInitDone) {
		// After a firmware update (or anything else that ran with peripherals active), start the
		// firmware with a real reset rather than a jump. A jump hands the firmware a live USB
		// session (enumerated, IRQ enabled, D+ pulled up), which on H7 left it unable to
		// enumerate. After the reset, the backdoor flag is already clear, so the bootloader jumps
		// straight to the firmware before starting anything.
#ifdef STM32H7XX
		// As in the firmware's reset_and_jump(): H7 USB doesn't come back after a reset taken with
		// the OTG clocks still enabled
		RCC->AHB1ENR &= ~(RCC_AHB1ENR_USB1OTGHSEN | RCC_AHB1ENR_USB2OTGFSEN);
#endif
		NVIC_SystemReset();
	}

	/* reset the HAL */
	chSysDisable();

	// Clear all MPU settings, as they may immediately cause a fault after the jump to firmware
	mpuDisable();
	for (int i = 0; i < 8; i++) {
		mpuConfigureRegion(i, 0, 0);
	}
	__DSB();
	__ISB();

	/* reset the timer */
	TimerReset();
	/* remap user program's vector table */
	SCB->VTOR = CPU_USER_PROGRAM_VECTABLE_OFFSET & (blt_int32u)0x1FFFFF80;
	/* set the address where the bootloader needs to jump to. this is the address of
	 * the 2nd entry in the user program's vector table. this address points to the
	 * user program's reset handler.
	 */
	pProgResetHandler = (void (*)(void))(*((blt_addr*)CPU_USER_PROGRAM_STARTADDR_PTR));
	/* The Cortex-M4 core has interrupts enabled out of reset. the bootloader
	 * explicitly disables these for security reasons. Enable them here again, so it does
	 * not have to be done by the user program.
	 */
	/* start the user program by activating its reset interrupt service routine */
	pProgResetHandler();
#if (BOOT_COM_DEFERRED_INIT_ENABLE > 0) && (BOOT_COM_ENABLE > 0)
	/* theoretically, the code never gets here because the user program should now be
	 * running and the previous function call should not return. In case it did return
	 * for whatever reason, make sure all communication interfaces are initialized so that
	 * firmware updates can be started.
	 */
	ComDeferredInit();
#endif
} /*** end of CpuStartUserProgram ***/
