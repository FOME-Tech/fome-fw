CMSIS_DSP_DIR = $(PROJECT_DIR)/ext/cmsis-dsp

ALLCSRC += \
	$(CMSIS_DSP_DIR)/Source/arm_rfft_fast_f32.c \
	$(CMSIS_DSP_DIR)/Source/arm_cfft_f32.c \
	$(CMSIS_DSP_DIR)/Source/arm_cfft_radix8_f32.c \
	$(CMSIS_DSP_DIR)/Source/arm_bitreversal2.c \
	$(CMSIS_DSP_DIR)/Source/arm_common_tables_bitrev512.c \
	$(CMSIS_DSP_DIR)/Source/arm_common_tables_twiddle1024.c \

ALLINC += $(CMSIS_DSP_DIR)/Include
