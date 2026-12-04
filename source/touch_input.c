/* SPDX-License-Identifier: GPL-3.0-only */
#include "touch_input.h"
#include <string.h>
static uint16_t read16(const uint8_t *p) {
  return p[0] | (uint16_t)p[1] << 8;
}
static uint32_t read32(const uint8_t *p) {
  return read16(p) | (uint32_t)read16(p + 2) << 16;
}
bool touch_calibration_parse(const uint8_t *config,
                             size_t size,
                             TouchCalibration *out) {
  if (!out) {
    return false;
  }
  memset(out, 0, sizeof(*out));
  if (!config || size < 4) {
    return false;
  }
  unsigned count = read16(config), start = read16(config + 2);
  const uint8_t *block = NULL;
  if (start > size || start < 4 || count > (start - 4) / 12) {
    return false;
  }
  for (unsigned i = 0; i < count; i++) {
    const uint8_t *entry = config + 4 + i * 12;
    unsigned offset = read32(entry + 4), bytes = read16(entry + 8);
    if (bytes > 4 &&
        (offset < start || offset > size || bytes > size - offset)) {
      return false;
    }
    if (read32(entry) == 0x40000) {
      if (block || bytes != 16) {
        return false;
      }
      block = config + offset;
    }
  }
  if (!block) {
    return false;
  }
  for (unsigned i = 0; i < 2; i++) {
    out->raw_x[i] = read16(block + i * 8);
    out->raw_y[i] = read16(block + i * 8 + 2);
    out->x[i] = read16(block + i * 8 + 4);
    out->y[i] = read16(block + i * 8 + 6);
    if (out->raw_x[i] > 4095 || out->raw_y[i] > 4095 || out->x[i] >= 320 ||
        out->y[i] >= 240) {
      return false;
    }
  }
  out->valid = out->raw_x[1] > out->raw_x[0] && out->raw_y[1] > out->raw_y[0] &&
               out->x[1] > out->x[0] && out->y[1] > out->y[0];
  return out->valid;
}
static unsigned map_axis(unsigned raw,
                         const uint16_t raw_points[2],
                         const uint16_t points[2],
                         int maximum) {
  int value = (int)points[0] + ((int)raw - raw_points[0]) *
                                   ((int)points[1] - points[0]) /
                                   ((int)raw_points[1] - raw_points[0]);
  return value < 0 ? 0 : value > maximum ? (unsigned)maximum : (unsigned)value;
}
bool touch_calibration_map(const TouchCalibration *cal,
                           unsigned rx,
                           unsigned ry,
                           unsigned *x,
                           unsigned *y) {
  if (!cal || !cal->valid || rx > 4095 || ry > 4095 || !x || !y) {
    return false;
  }
  *x = map_axis(rx, cal->raw_x, cal->x, 319);
  *y = map_axis(ry, cal->raw_y, cal->y, 239);
  return true;
}
