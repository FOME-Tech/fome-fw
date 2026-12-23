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

#define _dbg_check_lock chibios_dbg_check_lock
#define _dbg_check_unlock chibios_dbg_check_unlock
#define _dbg_check_lock_from_isr chibios_dbg_check_lock_from_isr
#define _dbg_check_unlock_from_isr chibios_dbg_check_unlock_from_isr

#include "rt/src/chdebug.c"

#undef _dbg_check_lock
#undef _dbg_check_unlock
#undef _dbg_check_lock_from_isr
#undef _dbg_check_unlock_from_isr

void _dbg_check_lock(void) {
	chibios_dbg_check_lock();
	FOME_ON_LOCK_HOOK;
}

void _dbg_check_unlock(void) {
	FOME_ON_UNLOCK_HOOK;
	chibios_dbg_check_unlock();
}

void _dbg_check_lock_from_isr(void) {
	chibios_dbg_check_lock_from_isr();
	FOME_ON_LOCK_HOOK;
}

void _dbg_check_unlock_from_isr(void) {
	FOME_ON_UNLOCK_HOOK;
	chibios_dbg_check_unlock_from_isr();
}
