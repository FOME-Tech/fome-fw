#pragma once

#include "can.h"

// Configuration sequence step, see config_steps.cpp
void stopCanImu();
void startCanImu(bool isStartup);
void processCanRxImu(const CANRxFrame& frame);
