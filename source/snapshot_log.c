/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "snapshot_log.h"

uint32_t snapshot_log_complete(const SnapshotLogIo *log_io,
                               const void *data,
                               uint32_t size) {
  uint32_t written = 0;
  uint32_t res = size > SNAPSHOT_LOG_MAX
                     ? SNAPSHOT_LOG_SHORT_WRITE
                     : log_io->write(log_io->ctx, data, size, &written);
  if (!res && written != size) {
    res = SNAPSHOT_LOG_SHORT_WRITE;
  }
  if (!res) {
    res = log_io->sync(log_io->ctx);
  }
  uint32_t closed = log_io->close(log_io->ctx);
  return res ? res : closed;
}
