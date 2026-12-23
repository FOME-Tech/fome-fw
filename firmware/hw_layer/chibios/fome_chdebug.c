/**
 * @file fome_chdebug.c
 *
 * ChibiOS's chdebug.c, unmodified, with FOME's hooks added to every kernel lock and unlock.
 *
 * The kernel calls these four functions on each lock and unlock. ChibiOS's versions are renamed out of the way, and
 * replaced with ones that call both the original and the hook.
 */

#include "chconf.h"

#if CH_DBG_SYSTEM_STATE_CHECK != TRUE
#error "The kernel only calls the lock hooks with CH_DBG_SYSTEM_STATE_CHECK enabled"
#endif

// ChibiOS 21.11 has two leading underscores, and 20.3 one. The version isn't known until ch.h is included.
#define __dbg_check_lock chibios_dbg_check_lock
#define __dbg_check_unlock chibios_dbg_check_unlock
#define __dbg_check_lock_from_isr chibios_dbg_check_lock_from_isr
#define __dbg_check_unlock_from_isr chibios_dbg_check_unlock_from_isr
#define _dbg_check_lock chibios_dbg_check_lock
#define _dbg_check_unlock chibios_dbg_check_unlock
#define _dbg_check_lock_from_isr chibios_dbg_check_lock_from_isr
#define _dbg_check_unlock_from_isr chibios_dbg_check_unlock_from_isr

#include "rt/src/chdebug.c"

#undef __dbg_check_lock
#undef __dbg_check_unlock
#undef __dbg_check_lock_from_isr
#undef __dbg_check_unlock_from_isr
#undef _dbg_check_lock
#undef _dbg_check_unlock
#undef _dbg_check_lock_from_isr
#undef _dbg_check_unlock_from_isr

// If ChibiOS renames these functions then the renaming above does nothing, and the hooks would never run. This makes
// that a build error, as they would be undeclared.
__attribute__((unused)) static void (*const renamedFunctions[])(void) = {
		chibios_dbg_check_lock,
		chibios_dbg_check_unlock,
		chibios_dbg_check_lock_from_isr,
		chibios_dbg_check_unlock_from_isr,
};

#if CH_KERNEL_MAJOR < 7
#define __dbg_check_lock _dbg_check_lock
#define __dbg_check_unlock _dbg_check_unlock
#define __dbg_check_lock_from_isr _dbg_check_lock_from_isr
#define __dbg_check_unlock_from_isr _dbg_check_unlock_from_isr
#endif

void __dbg_check_lock(void) {
	chibios_dbg_check_lock();
	FOME_ON_LOCK_HOOK;
}

void __dbg_check_unlock(void) {
	FOME_ON_UNLOCK_HOOK;
	chibios_dbg_check_unlock();
}

void __dbg_check_lock_from_isr(void) {
	chibios_dbg_check_lock_from_isr();
	FOME_ON_LOCK_HOOK;
}

void __dbg_check_unlock_from_isr(void) {
	FOME_ON_UNLOCK_HOOK;
	chibios_dbg_check_unlock_from_isr();
}
