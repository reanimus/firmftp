/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "brightness_fixture.h"
#include "../../source/arm11/brightness_native.c"

BacklightPwmCalBase g_blPwmCal;
static unsigned opened, closed, slot, fault, applied;
static bool cancelled;
McuSysModel MCU_getSystemModel(void) {
  return (McuSysModel)4;
}
void GFX_setLcdLuminance(u32 luminance) {
  applied = luminance;
}
static bool cancel(void) {
  return cancelled;
}
uint32_t nwm_request_native(const void *input,
                            uint32_t input_size,
                            void *output,
                            uint32_t output_size,
                            unsigned operation,
                            uint32_t offset,
                            unsigned section,
                            bool (*cancelled_fn)(void)) {
  assert(!offset && !section);
  if (operation == NWM_CLOSE) {
    assert(!input && !input_size && !output && !output_size && !cancelled_fn);
    ++closed;
    return fault == 5 ? NWM_IO : 0;
  }
  assert(cancelled_fn == cancel);
  if (operation == NWM_OPEN_CAL0 || operation == NWM_OPEN_CAL1) {
    assert(!((uintptr_t)input & 31) && !((uintptr_t)output & 31));
    assert(input_size == strlen(NWM_KEYS_DEFAULT) + 1 &&
           !strcmp(input, NWM_KEYS_DEFAULT));
    assert(output_size == sizeof(NwmContent));
    ++opened;
    slot = operation == NWM_OPEN_CAL1;
    if (fault == 1 || (fault == 2 && !slot)) {
      return NWM_NOT_FOUND;
    }
    memset(output, 0, output_size);
    ((NwmContent *)output)->size = fault == 3 ? 16 : sizeof(hwcal);
    return 0;
  }
  assert(operation == NWM_READ && output_size == sizeof(hwcal));
  assert(!input && !input_size && !((uintptr_t)output & 31));
  calibration_fixture();
  // The newer valid record has distinct coefficients as well as revision.
  hwcal[13] = slot ? 20 : 18;
  coefficient(1, slot ? 1.0f : 1.5f);
  seal();
  if (fault == 4 && slot) {
    hwcal[BRIGHTNESS_CAL_OFFSET] ^= 1;
  }
  memcpy(output, hwcal, sizeof(hwcal));
  return 0;
}
int main(void) {
  for (fault = 0; fault < 6; ++fault) {
    memset(&g_blPwmCal, 0, sizeof(g_blPwmCal));
    opened = closed = 0;
    BrightnessLimits limits = brightness_load_native(NWM_KEYS_DEFAULT, cancel);
    assert(closed == opened);
    assert(opened == (fault == 5 ? 1u : 2u));
    bool valid = fault == 0 || fault == 2 || fault == 4;
    assert(limits.calibrated == valid);
    if (valid) {
      assert(limits.minimum == 16 && limits.maximum == 142);
      assert(g_blPwmCal.coeffs[0][1] == (fault == 4 ? 1.5f : 1.0f));
    } else {
      assert(limits.minimum == 20 && limits.maximum == 64);
      assert(g_blPwmCal.hwBrightnessBase ==
             0);  // Invalid data never reaches LCD.
    }
  }
  opened = closed = 0;
  cancelled = true;
  assert(!brightness_load_native(NWM_KEYS_DEFAULT, cancel).calibrated &&
         !opened && !closed);
  assert(!brightness_load_native("nand:/invalid", cancel).calibrated &&
         !opened);
  brightness_apply_native(64);
  assert(applied == 64);
  puts(
      "Native brightness: fixed NAND reads, copy selection, fallback, "
      "cancellation and close gates PASS");
}
