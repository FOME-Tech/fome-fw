# FOME's changes to ChibiOS, kept here so that the ChibiOS submodule doesn't need patching.
#
# These are wrappers: a file that includes the original ChibiOS source with something redefined around it.
# The original is taken out of the build through CHIBIOS_REPLACED_CSRC, and the wrapper built instead. They work with
# or without FOME's old patches in the submodule.
#
# Include this after ChibiOS's own makefiles. Object files are named after the source file alone, so a replacement
# can't have the same file name as what it replaces.

CHIBIOS_OVERRIDES_DIR = $(PROJECT_DIR)/hw_layer/chibios

# So that wrappers can include sources by their path within ChibiOS, like "rt/src/chdebug.c"
ALLINC += $(CHIBIOS)/os
# For fome_hal_spi.h
ALLINC += $(CHIBIOS_OVERRIDES_DIR)

ifeq ($(PROJECT_CPU),simulator)
  CHIBIOS_REPLACED_CSRC += $(CHIBIOS)/os/hal/ports/simulator/%/hal_lld.c
  ALLCSRC += $(CHIBIOS_OVERRIDES_DIR)/fome_sim_hal_lld.c
else
  CHIBIOS_REPLACED_CSRC += $(CHIBIOS)/os/hal/ports/STM32/%/hal_lld.c
  ALLCSRC += $(CHIBIOS_OVERRIDES_DIR)/fome_stm32_hal_lld.c

  # Not in the simulator: it has no perf trace, and its realtime counter doesn't count CPU cycles, so there's nothing
  # to do on lock and unlock
  CHIBIOS_REPLACED_CSRC += $(CHIBIOS)/os/rt/src/chdebug.c
  ALLCSRC += $(CHIBIOS_OVERRIDES_DIR)/fome_chdebug.c

  CHIBIOS_REPLACED_CSRC += $(CHIBIOS)/os/hal/src/hal_spi.c
  ALLCSRC += $(CHIBIOS_OVERRIDES_DIR)/fome_hal_spi.c
endif
