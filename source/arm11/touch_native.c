/* SPDX-License-Identifier: GPL-3.0-only */
#include "types.h"
#include "arm11/drivers/codec.h"
#include "touch_native.h"
#include "app_ui.h"
#include "log_native.h"
TouchCalibration native_touch_calibration;
static bool enabled;
static uint32_t sampled;
static uint32_t last_valid;
/* Patched donor SPI latches a timeout and refuses further transfers. */
extern bool NSPI_failed(void);
bool touch_native_init(void) {
  if (!native_touch_calibration.valid) {
    return false;
  }
  CODEC_init();
  enabled = !NSPI_failed();
  return enabled;
}
void touch_native_poll(uint32_t milliseconds) {
  if (!enabled || (uint32_t)(milliseconds - sampled) < 33) {
    return;
  }
  sampled = milliseconds;
  CdcAdcData data = {0};
  bool available = CODEC_getRawAdcData(&data);
  if (NSPI_failed()) {
    enabled = false;
    app_ui_touch(false, 0, 0);
    event_log(
        &runtime_log, LOG_WARN, "input", "Touch unavailable; use buttons");
    return;
  }
  if (!available) {
    if ((uint32_t)(milliseconds - last_valid) >= 100) {
      app_ui_touch(false, 0, 0);
    }
    return;
  }
  last_valid = milliseconds;
  unsigned rx = __builtin_bswap16(data.touchX[0]),
           ry = __builtin_bswap16(data.touchY[0]), x, y;
  bool pressed = !(rx & 0x1000) &&
                 touch_calibration_map(
                     &native_touch_calibration, rx & 4095, ry & 4095, &x, &y);
  app_ui_touch(pressed, pressed ? x : 0, pressed ? y : 0);
}
