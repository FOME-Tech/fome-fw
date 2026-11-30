MODULES_INC += $(PROJECT_DIR)/controllers/modules/speedometer
MODULES_CPPSRC += $(PROJECT_DIR)/controllers/modules/speedometer/speedometer.cpp
MODULES_INCLUDE += \#include "speedometer.h"\n
MODULES_LIST += SpeedometerModule,

DDEFS += -DMODULE_SPEEDOMETER
