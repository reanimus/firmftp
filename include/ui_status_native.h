/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "app_ui.h"

// Startup only, after SD mount and before any log/FTP job. Reads cached
// geometry/counts without scanning; unknown usage is filled in by later
// samples. Returns true if ARM9 found a dirty SD volume at mount.
bool ui_status_native_prepare_space(void);
// Application context; no retained caller pointer. Charge-start/stop events
// refresh charging status on this call after its initial read. Only battery
// percentage is polled every five seconds. Set refresh_storage only while
// serving with both storage owners idle; IPC reads cached counters, not the
// card.
void ui_status_native_sample(uint32_t now,
                             int timezone_minutes,
                             bool refresh_storage,
                             AppUiSystemStatus *out);
