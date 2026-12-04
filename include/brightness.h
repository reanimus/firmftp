/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define BRIGHTNESS_CAL_OFFSET 0x6a0u
#define BRIGHTNESS_HWCAL_SIZE 0x9d0u
// Layout matches the pinned libn3ds BacklightPwmCalBase; native code asserts
// it.
typedef struct {
  float coefficients[3][3];
  uint8_t count, unknown;
  uint16_t levels[7], base, minimum;
} BrightnessCalibration;
typedef struct {
  unsigned minimum, maximum;
  bool calibrated;
} BrightnessLimits;
// Bounds/CRC/finite polynomial validation precede any hardware use. CRC detects
// corruption, not authenticity. No NAND data is written or exported.
bool brightness_calibration(const uint8_t *data,
                            size_t size,
                            unsigned model,
                            BrightnessCalibration *calibration,
                            BrightnessLimits *limits,
                            uint8_t *revision);
BrightnessLimits brightness_fallback(void);
unsigned brightness_clamp(unsigned luminance, BrightnessLimits limits);
BrightnessLimits brightness_load_native(const char *keys_path,
                                        bool (*cancel)(void));
void brightness_apply_native(unsigned luminance);

// Map the user fraction over the model's validated, calibration-limited range.
// 0 is minimum luminance, not LCD off. Never convert a non-finite float to int.
static inline unsigned brightness_luminance(float fraction,
                                            BrightnessLimits limits) {
  if (limits.maximum < limits.minimum ||
      !(fraction >= 0.0f && fraction <= 1.0f)) {
    return limits.minimum;
  }
  return limits.minimum +
         (unsigned)(fraction * (limits.maximum - limits.minimum) + 0.5f);
}
// Legacy nits are clamped before conversion. Used only when loading old INIs.
static inline float brightness_fraction(unsigned luminance,
                                        BrightnessLimits limits) {
  if (luminance <= limits.minimum || limits.maximum <= limits.minimum) {
    return 0.0f;
  }
  if (luminance >= limits.maximum) {
    return 1.0f;
  }
  return (float)(luminance - limits.minimum) /
         (limits.maximum - limits.minimum);
}
