
HW_MASS_STORAGE_SRC_C = $(PROJECT_DIR)/hw_layer/mass_storage/lib_scsi/lib_scsi.c \
						ext/uzlib/src/tinflate.c \
						ext/uzlib/src/tinfgzip.c

ALLINC += $(PROJECT_DIR)/ext/uzlib/src

# lib_scsi.c includes chprintf.h, but doesn't use it: its debug prints are disabled. FOME uses fome_snprintf.h instead,
# so chprintf.c isn't built.
ALLINC += $(CHIBIOS)/os/hal/lib/streams

ALLCPPSRC += $(PROJECT_DIR)/hw_layer/mass_storage/null_device.cpp \
			 $(PROJECT_DIR)/hw_layer/mass_storage/compressed_block_device.cpp \
			 $(PROJECT_DIR)/hw_layer/mass_storage/mass_storage_device.cpp \
			 $(PROJECT_DIR)/hw_layer/mass_storage/mass_storage_init.cpp \
