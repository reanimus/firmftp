/* SPDX-License-Identifier: GPL-3.0-only */
#include "brightness.h"
#include "nwm.h"
#include "ftp_memory.h"
#include "arm11/drivers/hw_cal.h"
#include "arm11/drivers/mcu.h"
#include "drivers/gfx.h"
#include <stdlib.h>
#include <string.h>

_Static_assert(offsetof(Hwcal, blPwn) == BRIGHTNESS_CAL_OFFSET, "HWCAL offset");
_Static_assert(sizeof(Hwcal) == BRIGHTNESS_HWCAL_SIZE, "HWCAL size");
_Static_assert(sizeof(BrightnessCalibration) == sizeof(BacklightPwmCalBase),
               "Calibration wire layout");
static FTP_WORK alignas(32) NwmContent calibration_info;
static FTP_WORK alignas(32) char calibration_keys[NWM_KEYS_PATH_MAX];

BrightnessLimits brightness_load_native(const char *keys_path,
                                        bool (*cancel)(void)) {
  BrightnessLimits selected = brightness_fallback();
  if (!keys_path || !nwm_key_path_valid(keys_path, strlen(keys_path))) {
    return selected;
  }
  uint8_t *data = aligned_alloc(32, (BRIGHTNESS_HWCAL_SIZE + 31u) & ~31u);
  if (!data) {
    return selected;
  }
  strcpy(calibration_keys, keys_path);
  uint8_t selected_revision = 0;
  BrightnessCalibration best = {0};
  for (unsigned slot = 0; slot < 2 && !(cancel && cancel()); ++slot) {
    uint32_t error = nwm_request_native(calibration_keys,
                                        strlen(calibration_keys) + 1,
                                        &calibration_info,
                                        sizeof(calibration_info),
                                        slot ? NWM_OPEN_CAL1 : NWM_OPEN_CAL0,
                                        0,
                                        0,
                                        cancel);
    if (!error && calibration_info.size == BRIGHTNESS_HWCAL_SIZE) {
      error = nwm_request_native(
          NULL, 0, data, BRIGHTNESS_HWCAL_SIZE, NWM_READ, 0, 0, cancel);
      BrightnessCalibration candidate;
      BrightnessLimits limits;
      uint8_t revision;
      if (!error &&
          brightness_calibration(data,
                                 BRIGHTNESS_HWCAL_SIZE,
                                 MCU_getSystemModel(),
                                 &candidate,
                                 &limits,
                                 &revision) &&
          (!selected.calibrated || revision > selected_revision)) {
        best = candidate;
        selected = limits;
        selected_revision = revision;
      }
    }
    uint32_t closed =
        nwm_request_native(NULL, 0, NULL, 0, NWM_CLOSE, 0, 0, NULL);
    if (closed) {
      selected = brightness_fallback();
      break;
    }
  }
  memset(data, 0, BRIGHTNESS_HWCAL_SIZE);
  free(data);
  if (selected.calibrated) {
    memcpy(&g_blPwmCal, &best, sizeof(best));
  }
  return selected;
}
void brightness_apply_native(unsigned luminance) {
  GFX_setLcdLuminance(luminance);
}
