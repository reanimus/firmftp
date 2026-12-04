/* SPDX-License-Identifier: GPL-3.0-only */
#include "touch_input.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put16(uint8_t *p, unsigned value) {
  p[0] = value;
  p[1] = value >> 8;
}
int main(void) {
  uint8_t config[64] = {1, 0, 16, 0, 0, 0, 4, 0, 16, 0, 0, 0, 16, 0, 0, 0};
  unsigned points[] = {400, 500, 20, 20, 3600, 3500, 300, 220};
  for (unsigned i = 0; i < 8; i++) {
    put16(config + 16 + i * 2, points[i]);
  }
  TouchCalibration cal;
  unsigned x, y;
  assert(touch_calibration_parse(config, sizeof(config), &cal));
  assert(touch_calibration_map(&cal, 400, 500, &x, &y) && x == 20 && y == 20);
  assert(touch_calibration_map(&cal, 2000, 2000, &x, &y) && x == 160 &&
         y == 120);
  assert(touch_calibration_map(&cal, 0, 0, &x, &y) && x == 0 && y == 0);
  assert(touch_calibration_map(&cal, 4095, 4095, &x, &y) && x == 319 &&
         y == 239);
  assert(!touch_calibration_map(&cal, 4096, 0, &x, &y));
  put16(config + 24, 400);
  assert(!touch_calibration_parse(config, sizeof(config), &cal));
  assert(!touch_calibration_map(&cal, 400, 500, &x, &y));
  for (size_t size = 0; size < 32; size++) {
    assert(!touch_calibration_parse(config, size, &cal));
  }
  puts("Touch calibration bounds and mapping passed");
  return 0;
}
