/* SPDX-License-Identifier: GPL-3.0-only */
#include "brightness.h"
#include <math.h>
#include <string.h>

static uint16_t read16(const uint8_t *data) {
  return (uint16_t)(data[0] | (uint16_t)data[1] << 8);
}
static uint32_t read32(const uint8_t *data) {
  return read16(data) | (uint32_t)read16(data + 2) << 16;
}
BrightnessLimits brightness_fallback(void) {
  // Donor launch-model coefficients are uncalibrated on other consoles. Limit
  // that fallback to the recommended range and tell the user it is nominal.
  return (BrightnessLimits){20, 64, false};
}
unsigned brightness_clamp(unsigned luminance, BrightnessLimits limits) {
  return luminance < limits.minimum   ? limits.minimum
         : luminance > limits.maximum ? limits.maximum
                                      : luminance;
}
bool brightness_calibration(const uint8_t *data,
                            size_t size,
                            unsigned model,
                            BrightnessCalibration *calibration,
                            BrightnessLimits *limits,
                            uint8_t *revision) {
  if (!data || !calibration || !limits || !revision ||
      size != BRIGHTNESS_HWCAL_SIZE || model > 5 ||
      read32(data) != 0x4c414343 || !(read16(data + 14) & (1u << 12)) ||
      read32(data + 8) < BRIGHTNESS_CAL_OFFSET + 0x40 - 0x200 ||
      read32(data + 8) > size - 0x200) {
    return false;
  }
  const uint8_t *record = data + BRIGHTNESS_CAL_OFFSET;
  uint16_t crc = 0x55aa;
  for (unsigned i = 0; i < 0x38; ++i) {
    crc ^= record[i];
    for (unsigned bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ ((crc & 1) ? 0xa001 : 0);
    }
  }
  if (crc != read16(record + 0x38)) {
    return false;
  }
  BrightnessCalibration parsed = {0};
  for (unsigned panel = 0; panel < 3; ++panel) {
    for (unsigned coefficient = 0; coefficient < 3; ++coefficient) {
      uint32_t bits = read32(record + (panel * 3 + coefficient) * 4);
      memcpy(&parsed.coefficients[panel][coefficient], &bits, sizeof(bits));
      if (!isfinite(parsed.coefficients[panel][coefficient])) {
        return false;
      }
    }
  }
  parsed.count = record[0x24];
  parsed.unknown = record[0x25];
  parsed.base = read16(record + 0x34);
  parsed.minimum = read16(record + 0x36);
  if (parsed.count != 5 || !parsed.base || parsed.base > 1024 ||
      !parsed.minimum || parsed.minimum > parsed.base) {
    return false;
  }
  for (unsigned i = 0; i < 7; ++i) {
    parsed.levels[i] = read16(record + 0x26 + i * 2);
    if (!parsed.levels[i] || (i && parsed.levels[i] < parsed.levels[i - 1])) {
      return false;
    }
  }
  bool newer = model == 2 || model == 4 || model == 5;
  BrightnessLimits bounds = {newer ? 16 : 20, newer ? 142 : 117, true};
  if (bounds.minimum < parsed.levels[0]) {
    bounds.minimum = parsed.levels[0];
  }
  if (bounds.maximum > parsed.levels[6]) {
    bounds.maximum = parsed.levels[6];
  }
  if (bounds.minimum > 64 || bounds.maximum < 64) {
    return false;
  }
  // Validate every selectable integer before the donor float-to-duty cast.
  // PWM must stay positive, monotonic and within one full duty period.
  for (unsigned panel = 0; panel < 3; ++panel) {
    float previous = 0;
    for (unsigned luminance = bounds.minimum; luminance <= bounds.maximum;
         ++luminance) {
      float value = parsed.coefficients[panel][0] * luminance * luminance +
                    parsed.coefficients[panel][1] * luminance +
                    parsed.coefficients[panel][2];
      if (!isfinite(value) || value < 0 || value < previous ||
          value > parsed.base) {
        return false;
      }
      previous = value;
    }
  }
  *calibration = parsed;
  *limits = bounds;
  *revision = data[13];
  return true;
}
