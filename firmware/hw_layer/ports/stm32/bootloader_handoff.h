#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Put back the reset state of everything a bootloader that jumped to us may have left running.
// Call first thing in __early_init(), with interrupts still masked.
void resetBootloaderHandoff(void);

#ifdef __cplusplus
}
#endif
