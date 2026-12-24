/*
 * @file chconf_common.h
 *
 * @date Apr 20, 2019
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#ifndef CONFIG_CHCONF_COMMON_H_
#define CONFIG_CHCONF_COMMON_H_

#ifdef __cplusplus
extern "C"
{
#endif /* __cplusplus */
 #ifndef __ASSEMBLER__
 #include <stdbool.h>
 #include <stdint.h>

 void irqEnterHook(void);
 void irqExitHook(void);
 void contextSwitchHook(void);
 void threadInitHook(void* tp);
 void onIdleEnterHook(void);
 void onIdleExitHook(void);

 // For the lock hooks below, see perf_trace.cpp and error_handling.cpp
 extern volatile bool perfTraceIsActive;
 void perfTraceOnLock(void);
 void perfTraceOnUnlock(void);
 extern uint32_t lastLockTime;
 extern uint32_t maxLockedDuration;
 #endif /* __ASSEMBLER__ */
#ifdef __cplusplus
}
#endif /* __cplusplus */

/*
 * Called on every kernel lock and unlock (from fome_chdebug.c), so they're macros and kept cheap: the
 * perf trace is only called in to while recording, and the longest time locked is measured in CPU cycles, from the
 * core's own counter rather than a timer peripheral.
 */
#define FOME_ON_LOCK_HOOK                                                   \
  do {                                                                      \
    if (perfTraceIsActive) {                                                \
      perfTraceOnLock();                                                    \
    }                                                                       \
    lastLockTime = (uint32_t)port_rt_get_counter_value();                   \
  } while (0)

#define FOME_ON_UNLOCK_HOOK                                                 \
  do {                                                                      \
    uint32_t lockedCycles = (uint32_t)port_rt_get_counter_value() - lastLockTime; \
    if (lockedCycles > maxLockedDuration) {                                 \
      maxLockedDuration = lockedCycles;                                     \
    }                                                                       \
    if (perfTraceIsActive) {                                                \
      perfTraceOnUnlock();                                                  \
    }                                                                       \
  } while (0)

/*
 * FOME's patched ChibiOS calls these from chdebug.h. They're empty because fome_chdebug.c calls the real ones above,
 * with or without the patch. Can be removed once the ChibiOS submodule is unmodified.
 */
#define ON_LOCK_HOOK do {} while (0)
#define ON_UNLOCK_HOOK do {} while (0)

#if !defined(_FROM_ASM_)
#ifdef __cplusplus
extern "C" {
#endif
  void boardInit(void);
#ifdef __cplusplus
}
#endif
#endif /* _FROM_ASM_ */

/*
 * ChibiOS 21.11 (RT 7) renamed its main instance from ch to ch0. The version isn't defined when this is included
 * from anything but ch.h, but then nothing uses ch0 either.
 */
#if defined(CH_KERNEL_MAJOR) && CH_KERNEL_MAJOR < 7
#define ch0 ch
#endif

/*
 * What ChibiOS 21.11 (RT 7) needs in addition to each chconf.h. 20.3 ignores all of this.
 */
#define _CHIBIOS_RT_CONF_VER_7_0_
#define CH_CFG_SMP_MODE                     FALSE
#define CH_CFG_USE_TIMESTAMP                FALSE
#define CH_CFG_OS_INSTANCE_EXTRA_FIELDS
// chSysInit() ends with an unlock that has no matching lock, so without this the unlock hook would measure from 0 and
// leave a huge maxLockedDuration
#define CH_CFG_OS_INSTANCE_INIT_HOOK(oip) { lastLockTime = (uint32_t)port_rt_get_counter_value(); }
#define CH_CFG_RUNTIME_FAULTS_HOOK(mask) {}

/*===========================================================================*/
/**
 * @name Kernel hooks
 * @{
 */
/*===========================================================================*/

/**
 * @brief   Threads descriptor structure extension.
 * @details User fields added to the end of the @p thread_t structure.
 */
#define CH_CFG_THREAD_EXTRA_FIELDS                                          \
  void *activeStack; \
  int remainingStack; \
  unsigned char threadId; \
  /* Add threads custom fields here.*/

/**
 * @brief   Threads initialization hook.
 * @details User initialization code added to the @p chThdInit() API.
 *
 * @note    It is invoked from within @p chThdInit() and implicitly from all
 *          the threads creation APIs.
 */
#define CH_CFG_THREAD_INIT_HOOK(tp) {                                       \
  threadInitHook(tp);                                                       \
}

/**
 * @brief   Context switch hook.
 * @details This hook is invoked just before switching between threads.
 */
#define CH_CFG_CONTEXT_SWITCH_HOOK(ntp, otp) {                              \
  contextSwitchHook();                                                      \
}

/**
 * @brief   ISR enter hook.
 */
#define CH_CFG_IRQ_PROLOGUE_HOOK() {                                        \
  /* IRQ prologue code here.*/                                              \
  irqEnterHook();                                                           \
}

/**
 * @brief   ISR exit hook.
 */
#define CH_CFG_IRQ_EPILOGUE_HOOK() {                                        \
  /* IRQ epilogue code here.*/                                              \
  irqExitHook();                                                            \
}


/**
 * @brief   Idle thread enter hook.
 * @note    This hook is invoked within a critical zone, no OS functions
 *          should be invoked from here.
 * @note    This macro can be used to activate a power saving mode.
 */
#define CH_CFG_IDLE_ENTER_HOOK() {                                          \
  onIdleEnterHook();                                                \
}

/**
 * @brief   Idle thread leave hook.
 * @note    This hook is invoked within a critical zone, no OS functions
 *          should be invoked from here.
 * @note    This macro can be used to deactivate a power saving mode.
 */
#define CH_CFG_IDLE_LEAVE_HOOK() {                                          \
  onIdleExitHook();                                               \
}


/**
 * declared as a macro so that this code does not use stack
 * so that it would not crash the error handler in case of stack issues
 */
#define hasOsPanicError() (ch0.dbg.panic_msg != NULL)

#ifndef __ASSEMBLER__
 #ifdef __cplusplus
  extern "C"
 #endif // __cplusplus
 void chDbgPanic3(const char *msg, const char * file, int line);
#endif // __ASSEMBLER__

#if !EFI_SIMULATOR
// The default is not quite large enough for some scenarios to guarantee no-overflow
#define PORT_INT_REQUIRED_STACK		128
#endif

#endif /* CONFIG_CHCONF_COMMON_H_ */
