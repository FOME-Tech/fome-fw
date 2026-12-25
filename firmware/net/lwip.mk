# lwIP, and what connects it to ChibiOS.
#
# This is ChibiOS's os/various/lwip_bindings/lwip.mk, except that lwIP comes from our submodule: ChibiOS only looks for it
# inside its own source tree, where it's supplied as an archive that has to be unpacked.

LWIPDIR = $(PROJECT_DIR)/ext/lwip/src

# Lists of lwIP's source files: COREFILES and so on
include $(LWIPDIR)/Filelists.mk

LWBINDINGS = $(CHIBIOS)/os/various/lwip_bindings

ALLCSRC += \
	$(COREFILES) \
	$(CORE4FILES) \
	$(APIFILES) \
	$(NETIFFILES) \
	$(HTTPFILES) \
	$(LWBINDINGS)/lwipthread.c \
	$(PROJECT_DIR)/net/lwip_sys_arch.c \

# Instead of ChibiOS's sys_now(), see lwip_sys_arch.c
ALLCPPSRC += $(PROJECT_DIR)/net/lwip_sys_now.cpp

ALLINC += \
	$(LWBINDINGS) \
	$(LWIPDIR)/include \
	$(CHIBIOS)/os/various
