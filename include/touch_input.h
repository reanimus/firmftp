/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct {
  uint16_t raw_x[2], raw_y[2], x[2], y[2];
  bool valid;
} TouchCalibration;
/* Borrow validated system /config bytes. No credentials are retained. */
bool touch_calibration_parse(const uint8_t *config,
                             size_t size,
                             TouchCalibration *out);
bool touch_calibration_map(const TouchCalibration *cal,
                           unsigned raw_x,
                           unsigned raw_y,
                           unsigned *x,
                           unsigned *y);
