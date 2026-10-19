/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>
#define SNAPSHOT_LOG_SHORT_WRITE 203u
#define SNAPSHOT_LOG_MAX 32768u
typedef struct {
  void *ctx;
  uint32_t (*write)(void *, const void *, uint32_t, uint32_t *);
  uint32_t (*sync)(void *);
  uint32_t (*close)(void *);
} SnapshotLogIo;

// Caller has exclusively created/opened one file. Always closes once, even on
// failure. No retry, overwrite, deletion, or publication. Caller owns the bytes
// for the complete synchronous call. Filesystem errors remain distinct.
uint32_t snapshot_log_complete(const SnapshotLogIo *log_io,
                               const void *data,
                               uint32_t size);
