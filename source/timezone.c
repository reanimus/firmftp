/* SPDX-License-Identifier: GPL-3.0-only */
#include "timezone.h"
#include <string.h>
#include "timezone_catalog.inc"
#include "timezone_version.h"

static uint32_t read32(const uint8_t *p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 |
         p[3];
}
static int32_t signed32(const uint8_t *p) {
  uint32_t n = read32(p);
  return n <= INT32_MAX ? (int32_t)n : -1 - (int32_t)(UINT32_MAX - n);
}
static int64_t signed64(const uint8_t *p) {
  uint64_t n = (uint64_t)read32(p) << 32 | read32(p + 4);
  return n <= INT64_MAX ? (int64_t)n : -1 - (int64_t)(UINT64_MAX - n);
}
// RFC 9636 counts are checked before arithmetic or pointer construction. The
// packaged database uses POSIX time without leap corrections, like the RTC.
static bool block(const uint8_t *data,
                  size_t length,
                  unsigned width,
                  size_t *size) {
  if (length < 44 || memcmp(data, "TZif", 4) ||
      (data[4] != '2' && data[4] != '3' && data[4] != '4')) {
    return false;
  }
  for (unsigned i = 5; i < 20; ++i) {
    if (data[i]) {
      return false;
    }
  }
  uint32_t utc = read32(data + 20), standard = read32(data + 24);
  uint32_t leaps = read32(data + 28), times = read32(data + 32);
  uint32_t types = read32(data + 36), chars = read32(data + 40);
  if (!types || types > 256 || times > 1024 || !chars || chars > 4096 ||
      leaps || (utc && utc != types) || (standard && standard != types)) {
    return false;
  }
  *size = 44 + times * (width + 1) + types * 6 + chars + standard + utc;
  return *size <= length;
}
bool timezone_parse(TimeZone *zone, const uint8_t *data, size_t length) {
  if (!zone) {
    return false;
  }
  memset(zone, 0, sizeof(*zone));
  size_t first, second;
  if (!data || length > TIMEZONE_FILE_MAX || !block(data, length, 4, &first) ||
      !block(data + first, length - first, 8, &second)) {
    return false;
  }
  const uint8_t *header = data + first;
  uint32_t times = read32(header + 32), types = read32(header + 36);
  uint32_t chars = read32(header + 40);
  TimeZone candidate = {
      .times = header + 44, .transition_count = times, .type_count = types};
  candidate.indices = candidate.times + times * 8;
  candidate.types = candidate.indices + times;
  const uint8_t *names = candidate.types + types * 6;
  candidate.names = names;
  // zic -r/-R expands all future rules through the FAT horizon. Do not accept
  // a generic slim file whose POSIX footer would be needed after its last row.
  if (times < 2 || signed64(candidate.times) != 0 ||
      signed64(candidate.times + (times - 1) * 8) != TIMEZONE_END ||
      length != first + second + 2 || data[length - 2] != '\n' ||
      data[length - 1] != '\n') {
    return false;
  }
  for (uint32_t i = 0; i < types; ++i) {
    const uint8_t *type = candidate.types + i * 6;
    int32_t offset = signed32(type);
    if (offset < -89999 || offset > 93599 || type[4] > 1 || type[5] >= chars ||
        !memchr(names + type[5], 0, chars - type[5])) {
      return false;
    }
  }
  for (uint32_t i = 0; i < times; ++i) {
    if (candidate.indices[i] >= types ||
        (i && signed64(candidate.times + i * 8) <=
                  signed64(candidate.times + (i - 1) * 8))) {
      return false;
    }
  }
  uint32_t standard = read32(header + 24), utc = read32(header + 20);
  const uint8_t *flags = names + chars;
  for (uint32_t i = 0; i < standard + utc; ++i) {
    if (flags[i] > 1) {
      return false;
    }
  }
  for (uint32_t i = 0; i < utc; ++i) {
    if (flags[standard + i] && (!standard || !flags[i])) {
      return false;
    }
  }
  *zone = candidate;
  return true;
}
bool timezone_offset(const TimeZone *zone, int64_t utc, int32_t *seconds) {
  if (!zone || !zone->times || !seconds || utc < 0 || utc >= TIMEZONE_END) {
    return false;
  }
  uint32_t low = 0, high = zone->transition_count;
  while (low + 1 < high) {
    uint32_t middle = low + (high - low) / 2;
    if (signed64(zone->times + middle * 8) <= utc) {
      low = middle;
    } else {
      high = middle;
    }
  }
  const uint8_t *type = zone->types + zone->indices[low] * 6;
  if (!strcmp((const char *)zone->names + type[5], "-00")) {
    return false;
  }
  *seconds = signed32(type);
  return true;
}
bool timezone_local_utc(const TimeZone *zone, int64_t local, int64_t *utc) {
  if (!zone || !zone->types || !utc || local < -93599 ||
      local >= TIMEZONE_END + 93599) {
    return false;
  }
  bool found = false;
  int64_t best = INT64_MAX;
  for (uint32_t i = 0; i < zone->type_count; ++i) {
    int32_t offset = signed32(zone->types + i * 6), actual;
    int64_t candidate = local - offset;
    if (timezone_offset(zone, candidate, &actual) && actual == offset &&
        candidate < best) {
      best = candidate;
      found = true;
    }
  }
  if (found) {
    *utc = best;
  }
  return found;
}
const char *timezone_version(void) {
  return TIMEZONE_VERSION;
}
size_t timezone_count(void) {
  return sizeof(zone_names) / sizeof(*zone_names);
}
const char *timezone_name(size_t index) {
  return index < timezone_count() ? zone_names[index] : NULL;
}
bool timezone_name_valid(const char *name) {
  if (!name) {
    return false;
  }
  if (!*name) {
    return true;
  }
  for (size_t i = 0; i < timezone_count(); ++i) {
    if (!strcmp(name, zone_names[i])) {
      return true;
    }
  }
  return false;
}
