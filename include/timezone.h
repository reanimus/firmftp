/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TIMEZONE_FILE_MAX 16384u
#define TIMEZONE_END INT64_C(4354819200)  // 2108-01-01, exclusive.
// Validated view borrowing its TZif storage. Keep bytes alive until all users
// of this view have stopped. No allocations, I/O, libc TZ or global clock
// state.
typedef struct {
  const uint8_t *times, *indices, *types, *names;
  uint32_t transition_count, type_count;
} TimeZone;
bool timezone_parse(TimeZone *zone, const uint8_t *data, size_t length);
bool timezone_offset(const TimeZone *zone, int64_t utc, int32_t *seconds);
// FAT has no fold bit: choose the earliest UTC during a repeated local time.
// Nonexistent spring-forward local times fail instead of inventing timestamps.
bool timezone_local_utc(const TimeZone *zone, int64_t local, int64_t *utc);
const char *timezone_version(void);
size_t timezone_count(void);
const char *timezone_name(size_t index);
// Empty means the legacy fixed offset; otherwise require a catalogue entry.
bool timezone_name_valid(const char *name);
// ARM11 startup/drained reload: select a view of the embedded TZif database.
// No allocation or filesystem I/O. Unknown names/invalid data fail, with no
// fallback. The view remains valid until the next call; bytes live for the
// boot.
bool timezone_load_native(const char *name, const TimeZone **zone);
