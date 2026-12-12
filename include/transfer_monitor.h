/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "app_ui.h"
#include "ftp.h"

typedef struct {
  uint64_t transfer_id, bytes, bytes_per_second;
  uint32_t sampled_ms;
  bool rate_valid;
} TransferSample;

// ARM11 application owner. Cleared at boot, independent of log filters and
// FTP session lifetime. No sockets, paths or filesystem handles retained.
typedef struct {
  TransferSample samples[FTP_MAX_SESSIONS];
  AppUiFileResult recent[APP_UI_RECENT_FILES];
  unsigned recent_count;
} TransferMonitor;

void transfer_monitor_event(TransferMonitor *monitor, const FtpEvent *event);
void transfer_monitor_client(TransferMonitor *monitor,
                             unsigned slot,
                             const FtpClientView *client,
                             uint32_t now_ms,
                             AppUiTransfer *transfer);
