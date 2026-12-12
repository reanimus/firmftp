/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Owned by the ARM11 input pump. Zero initialization matches GFX_init with
// both backlights on. The pump continues servicing FTP in every state.
typedef struct {
  uint32_t last_activity_ms, lid_check_ms;
  bool sampled, closed, dimmed, off, wait_release;
  bool warned;
} DisplayPower;

// Application context only, before dispatching either touch or pad input.
// False suppresses both devices through release of a wake gesture.
bool display_power_poll(DisplayPower *power,
                        uint32_t now,
                        bool input,
                        uint32_t timeout_seconds,
                        unsigned luminance,
                        unsigned minimum);

// Report a single warning per low-battery episode during transfers.
bool display_power_warning(DisplayPower *power,
                           bool valid,
                           unsigned percent,
                           bool charging,
                           bool transferring);
