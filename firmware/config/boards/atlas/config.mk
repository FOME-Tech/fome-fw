# Atlas is always STM32H743, no matter what was asked for. This has to be here and not in board.mk, which is included
# too late to affect which startup code and port are used.
ifneq ($(PROJECT_CPU),simulator)
  override PROJECT_CPU = ARCH_STM32H7
endif
