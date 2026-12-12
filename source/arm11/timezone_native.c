/* SPDX-License-Identifier: GPL-3.0-only */
#include "timezone.h"
#include <string.h>
#ifdef __3DS__
#define TIMEZONE_STORAGE __attribute__((section(".timezone"), aligned(4)))
#else
#define TIMEZONE_STORAGE
#endif
#include "timezone_embedded.inc"
#undef TIMEZONE_STORAGE

// The chainloader supplies immutable TZif bytes in reserved FCRAM. This view
// borrows them for the whole boot. Parse separately before publishing the
// replacement in application context so a failed selection leaves it intact.
static TimeZone loaded;
bool timezone_load_native(const char *name, const TimeZone **zone) {
  if (!zone) {
    return false;
  }
  *zone = NULL;
  if (!timezone_name_valid(name)) {
    return false;
  }
  TimeZone candidate = {0};
  if (!*name) {
    return true;
  }
  size_t entries = sizeof(zone_data_entries) / sizeof(*zone_data_entries);
  if (entries != timezone_count()) {
    return false;
  }
  for (size_t i = 0; i < entries; ++i) {
    if (strcmp(name, timezone_name(i))) {
      continue;
    }
    uint32_t offset = zone_data_entries[i].offset;
    uint32_t length = zone_data_entries[i].length;
    if (offset > sizeof(zone_data_bytes) ||
        length > sizeof(zone_data_bytes) - offset ||
        !timezone_parse(&candidate, zone_data_bytes + offset, length)) {
      return false;
    }
    loaded = candidate;
    *zone = &loaded;
    return true;
  }
  return false;
}
