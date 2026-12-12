/* SPDX-License-Identifier: GPL-3.0-only */
#include "transfer_monitor.h"
#include <stdio.h>
#include <string.h>

// Paths are validated UTF-8. Truncate only at a code point boundary.
static void copy_basename(char *output, size_t capacity, const char *path) {
  const char *name = strrchr(path, '/');
  name = name ? name + 1 : path;
  size_t length = strlen(name);
  if (length >= capacity) {
    length = capacity - 1;
    while (length && ((unsigned char)name[length] & 0xc0) == 0x80) {
      --length;
    }
  }
  memcpy(output, name, length);
  output[length] = 0;
}

void transfer_monitor_event(TransferMonitor *monitor, const FtpEvent *event) {
  if ((event->type != FTP_EVENT_TRANSFER_DONE &&
       event->type != FTP_EVENT_TRANSFER_FAILED) ||
      (event->transfer != FTP_TRANSFER_DOWNLOAD &&
       event->transfer != FTP_TRANSFER_UPLOAD)) {
    return;
  }
  if (monitor->recent_count < APP_UI_RECENT_FILES) {
    ++monitor->recent_count;
  }
  AppUiFileResult *latest = monitor->recent;
  memmove(latest + 1, latest, (monitor->recent_count - 1) * sizeof(*latest));
  *latest =
      (AppUiFileResult){.uploading = event->transfer == FTP_TRANSFER_UPLOAD,
                        .bytes = event->bytes};
  copy_basename(latest->filename, sizeof(latest->filename), event->path);
  if (event->type == FTP_EVENT_TRANSFER_FAILED) {
    latest->cancelled =
        !event->failure_result && (event->code == 0 || event->code == 226);
    latest->failed = !latest->cancelled;
    if (latest->failed) {
      snprintf(latest->reason,
               sizeof(latest->reason),
               "%s",
               ftp_failure_reason(
                   event->code, event->failure_op, event->failure_result));
    }
  }
}

void transfer_monitor_client(TransferMonitor *monitor,
                             unsigned slot,
                             const FtpClientView *client,
                             uint32_t now_ms,
                             AppUiTransfer *transfer) {
  *transfer = (AppUiTransfer){.slot = slot,
                              .session_id = client->session_id,
                              .authenticated = client->authenticated,
                              .transferring = client->transferring,
                              .listing = client->listing,
                              .uploading = client->uploading,
                              .cancelling = client->cancelling,
                              .finishing = client->finishing,
                              .download_total = client->download_total,
                              .bytes = client->bytes};
  snprintf(transfer->peer,
           sizeof(transfer->peer),
           "%u.%u.%u.%u",
           client->peer[0],
           client->peer[1],
           client->peer[2],
           client->peer[3]);
  if (!client->transferring || slot >= FTP_MAX_SESSIONS) {
    return;
  }
  copy_basename(transfer->filename, sizeof(transfer->filename), client->path);
  // A slot can change files (even the same path) between two UI frames.
  // Compare identities before subtracting counters. Include stalls in the
  // rate and do not extrapolate from the first partial snapshot.
  TransferSample *sample = &monitor->samples[slot];
  uint32_t elapsed = now_ms - sample->sampled_ms;
  if (sample->transfer_id != client->transfer_id ||
      client->bytes < sample->bytes) {
    *sample = (TransferSample){.transfer_id = client->transfer_id,
                               .bytes = client->bytes,
                               .sampled_ms = now_ms};
  } else if (elapsed >= 1000) {
    sample->bytes_per_second = (client->bytes - sample->bytes) * 1000 / elapsed;
    sample->rate_valid = true;
    sample->sampled_ms = now_ms;
    sample->bytes = client->bytes;
  }
  transfer->rate_valid = sample->rate_valid;
  transfer->bytes_per_second = sample->bytes_per_second;
}
