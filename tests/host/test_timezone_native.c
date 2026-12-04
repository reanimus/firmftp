/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "../../source/arm11/timezone_native.c"

// No filesystem IPC shims are linked: selecting any zone must work entirely
// from the embedded image. Host files below are independent reference outputs.
int main(void) {
  const TimeZone *zone = NULL;
  assert(!timezone_load_native("Etc/UTC", NULL));
  assert(!timezone_load_native(NULL, &zone) && !zone);
  assert(timezone_load_native("", &zone) && !zone);
  assert(!timezone_load_native("../Etc/UTC", &zone) && !zone);
  assert(!timezone_load_native("Unknown/Zone", &zone) && !zone);
  size_t total_bytes = 0;
  for (size_t i = 0; i < timezone_count(); ++i) {
    char path[160];
    snprintf(path,
             sizeof(path),
             "build/tzdb/%s/zoneinfo/%s",
             timezone_version(),
             timezone_name(i));
    FILE *file = fopen(path, "rb");
    assert(file);
    uint8_t reference[TIMEZONE_FILE_MAX];
    size_t size = fread(reference, 1, sizeof(reference), file);
    assert(!ferror(file) && feof(file));
    assert(!fclose(file));
    assert(zone_data_entries[i].length == size);
    assert(zone_data_entries[i].offset <= sizeof(zone_data_bytes) - size);
    assert(!memcmp(
        zone_data_bytes + zone_data_entries[i].offset, reference, size));
    assert(timezone_load_native(timezone_name(i), &zone) && zone);
    assert(zone->times >= zone_data_bytes &&
           zone->times < zone_data_bytes + sizeof(zone_data_bytes));
    total_bytes += size;
  }
  assert(sizeof(zone_data_bytes) < total_bytes);
  assert(sizeof(zone_data_bytes) + sizeof(zone_data_entries) <= 512 * 1024);
  assert(timezone_load_native("Etc/UTC", &zone) && zone);
  int32_t offset;
  assert(timezone_offset(zone, 2000000000, &offset) && offset == 0);
  const uint8_t *utc_data = zone->times;
  assert(timezone_load_native("UTC", &zone) && zone->times == utc_data);
  assert(timezone_load_native("America/Los_Angeles", &zone));
  assert(timezone_offset(zone, 1735689600, &offset) && offset == -28800);
  assert(timezone_offset(zone, 1751328000, &offset) && offset == -25200);
  assert(timezone_load_native("", &zone) && !zone);
  puts(
      "Embedded timezone: all TZif bytes match zic, aliases share storage, "
      "selection/DST/legacy fallback without filesystem IPC PASS");
}
