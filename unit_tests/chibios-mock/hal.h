/**
 * @file hal.h
 *
 * Stands in for the ChibiOS HAL, for code that only needs its block device interface. The interface is the real one.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PACKED_VAR __attribute__((packed))

#define HAL_SUCCESS false
#define HAL_FAILED true

// In this order: hal_ioblock.h needs hal_objects.h, but doesn't include it
#include "../../firmware/ext/ChibiOS/os/hal/include/hal_objects.h"
#include "../../firmware/ext/ChibiOS/os/hal/include/hal_ioblock.h"
