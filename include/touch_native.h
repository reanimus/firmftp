/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "touch_input.h"
extern TouchCalibration native_touch_calibration;
uint32_t touch_calibration_load_native(const char *key_path,
                                       bool (*cancel)(void));
bool touch_native_init(void);
void touch_native_poll(uint32_t milliseconds);
