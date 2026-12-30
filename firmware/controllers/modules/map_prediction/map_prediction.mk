MODULES_INC += $(PROJECT_DIR)/controllers/modules/map_prediction
MODULES_CPPSRC += $(PROJECT_DIR)/controllers/modules/map_prediction/map_predictor.cpp
MODULES_CPPSRC += $(PROJECT_DIR)/controllers/modules/map_prediction/manifold_model.cpp
MODULES_INCLUDE += \#include "map_predictor.h"\n
MODULES_LIST += MapPredictor,
