/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "snapshot_log.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
  unsigned capacity;
  unsigned write_error;
  unsigned sync_error;
  unsigned close_error;
  unsigned writes;
  unsigned syncs;
  unsigned closes;
} Fake;

static uint32_t write_fake(void *ctx,
                           const void *data,
                           uint32_t size,
                           uint32_t *count) {
  Fake *f = ctx;
  (void)data;
  ++f->writes;
  *count = size > f->capacity ? f->capacity : size;
  return f->write_error;
}

static uint32_t sync_fake(void *ctx) {
  Fake *f = ctx;
  ++f->syncs;
  return f->sync_error;
}

static uint32_t close_fake(void *ctx) {
  Fake *f = ctx;
  ++f->closes;
  return f->close_error;
}

static unsigned complete(Fake *f, unsigned size) {
  SnapshotLogIo io = {f, write_fake, sync_fake, close_fake};
  return snapshot_log_complete(&io, "fixture", size);
}

int main(void) {
  Fake f = {.capacity = 1536};
  assert(complete(&f, 513) == 0 && f.closes == 1 && f.syncs == 1);
  f = (Fake){.capacity = 1536};
  assert(complete(&f, 0) == 0 && f.closes == 1 && f.syncs == 1);
  f = (Fake){.capacity = 0};
  assert(complete(&f, 513) == SNAPSHOT_LOG_SHORT_WRITE && f.closes == 1 &&
         f.syncs == 0);
  f = (Fake){.capacity = 512};
  assert(complete(&f, 513) == SNAPSHOT_LOG_SHORT_WRITE && f.closes == 1 &&
         f.writes == 1);
  f = (Fake){.capacity = 513, .write_error = 8};
  assert(complete(&f, 513) == 8 && f.closes == 1 && f.syncs == 0);
  f = (Fake){.capacity = 513, .sync_error = 9};
  assert(complete(&f, 513) == 9 && f.closes == 1);
  f = (Fake){.capacity = 513, .close_error = 10};
  assert(complete(&f, 513) == 10 && f.closes == 1);
  f = (Fake){.capacity = 513, .sync_error = 9, .close_error = 10};
  assert(complete(&f, 513) == 9 && f.closes == 1);
  f = (Fake){.capacity = SNAPSHOT_LOG_MAX};
  assert(complete(&f, SNAPSHOT_LOG_MAX) == 0 && f.closes == 1 && f.syncs == 1);
  f = (Fake){.capacity = SNAPSHOT_LOG_MAX};
  assert(complete(&f, SNAPSHOT_LOG_MAX + 1) == SNAPSHOT_LOG_SHORT_WRITE &&
         f.closes == 1 && !f.writes && !f.syncs);
  puts("PASS log full-card, short-write, write/sync/close failures, bounds");
}
