/* SPDX-License-Identifier: GPL-3.0-only */
#include "display_power.h"
#include "app_ui.h"
#include "arm11/drivers/mcu.h"
#include "drivers/gfx.h"

// Pinned libn3ds hidInit maps inverted EX_HW_STAT bit 1 to KEY_SHELL.
// Read actual state on an edge because both edges may have coalesced. While
// dark under a closed lid, recover from a missed open IRQ or failed I2C read.
static bool lid_opened(DisplayPower *power, uint32_t now) {
  uint32_t events = MCU_getIrqs(MCU_IRQ_SHELL_CLOSE | MCU_IRQ_SHELL_OPEN);
  if (power->sampled && !events &&
      (!power->closed || (uint32_t)(now - power->lid_check_ms) < 1000)) {
    return false;
  }
  if (!power->sampled) {
    power->last_activity_ms = now;
    power->sampled = true;
  }
  power->lid_check_ms = now;
  bool was_closed = power->closed;
  uint8_t status;
  if (MCU_readRegArray(MCU_REG_EX_HW_STAT, &status, 1)) {
    power->closed = !(status & (1u << 1));
  } else if (events) {
    // Prefer a visible display if a simultaneous close/open cannot be read.
    power->closed = events == MCU_IRQ_SHELL_CLOSE;
  }
  return !power->closed && (was_closed || (events & MCU_IRQ_SHELL_OPEN));
}

bool display_power_poll(DisplayPower *power,
                        uint32_t now,
                        bool input,
                        uint32_t timeout_seconds,
                        unsigned luminance,
                        unsigned minimum) {
  bool opened = lid_opened(power, now);
  if (input || opened) {
    power->last_activity_ms = now;
  }
  uint32_t idle_ms = now - power->last_activity_ms;
  uint32_t timeout_ms = timeout_seconds * 1000u;
  // Stay asleep across the monotonic timer's wrap until a local wake.
  bool off = power->closed ||
             (timeout_ms &&
              (idle_ms >= timeout_ms || (power->off && !input && !opened)));
  if (off) {
    if (!power->off) {
      app_ui_screen_off();
      GFX_powerOffBacklight(GFX_BL_BOTH);
      power->off = true;
    }
    return false;
  }
  if (input && (power->off || power->dimmed || opened)) {
    power->wait_release = true;
  }
  // At minimum brightness there is no visible dim transition, so the next
  // input is still a normal action until the backlights actually turn off.
  bool dim =
      luminance > minimum && timeout_ms && idle_ms >= timeout_ms - 15000u;
  if (power->off) {
    // The PWM denominator is valid only after enabling the backlights.
    GFX_powerOnBacklight(GFX_BL_BOTH);
  }
  if (power->off || dim != power->dimmed) {
    brightness_apply_native(dim ? minimum : luminance);
  }
  power->off = false;
  power->dimmed = dim;
  if (!input) {
    power->wait_release = false;
  }
  return !power->wait_release;
}

bool display_power_warning(DisplayPower *power,
                           bool valid,
                           unsigned percent,
                           bool charging,
                           bool transferring) {
  if (charging || (valid && percent > 12)) {
    power->warned = false;
  }
  if (!power->warned && transferring && valid && percent <= 10 && !charging) {
    power->warned = true;
    return true;
  }
  return false;
}
