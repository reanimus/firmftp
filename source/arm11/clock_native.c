/* SPDX-License-Identifier: GPL-3.0-only */
#include "types.h"
#include "arm11/drivers/mcu.h"
#include "drivers/cache.h"
#include "drivers/pxi.h"
#include "ipc_arguments.h"
#include "ftp_memory.h"
#include "ftp_time.h"
#include "clock_native.h"
#include "platform.h"
#include "new3ds.h"

// One atomic word, exclusive cache line. ARM11 writes/cleans; ARM9 only reads
// after invalidating. Never share the line with ARM9-owned data.
static FTP_WORK alignas(32) uint32_t fat_clock[8];
static int offset;
static const TimeZone *selected_timezone;
void clock_native_timezone(const TimeZone *zone) {
  selected_timezone = zone;
}
static int64_t cached_utc;
static bool valid_utc;
bool clock_native_utc(int64_t *seconds) {
  if (!valid_utc) {
    return false;
  }
  *seconds = cached_utc;
  return true;
}

static uint32_t last;
static bool enabled;
static bool polled;
void clock_native_poll(uint32_t now) {
  if (!enabled || (polled && (uint32_t)(now - last) < 1000)) {
    return;
  }
  last = now;
  polled = true;
  RtcTimeDate rtc;
  valid_utc = MCU_getRtcTimeDate(&rtc) &&
              ftp_rtc_utc((const uint8_t *)&rtc, 0, &cached_utc);
  clock_native_apply_timezone(selected_timezone, offset);
}

// ARM9 already owns the registration. Update only the shared clock word.
void clock_native_apply_timezone(const TimeZone *zone, int minutes) {
  selected_timezone = zone;
  offset = minutes;
  fat_clock[0] =
      valid_utc ? ftp_zone_utc_fat(cached_utc, offset, selected_timezone) : 0;
  cleanDCacheRange(fat_clock, sizeof(fat_clock));
  new3ds_outer_sync();
}

void clock_native_configure(int fat_offset) {
  offset = fat_offset;
  enabled = true;
  polled = false;
  clock_native_poll(0);
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FCLOCK)] = {0};
  // FCLOCK registers a persistent address as a scalar, not a receive buffer.
  ipc_set_parameter(
      arguments, IPC_CMD9_FCLOCK, 0, (uint32_t)(uintptr_t)fat_clock);
  if (PXI_sendCmd(
          IPC_CMD9_FCLOCK, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FCLOCK))) {
    platform_fault("FS_CLOCK_SETUP");
  }
}

bool clock_native_set_utc(int64_t seconds, uint32_t now_ms) {
  if (!enabled || seconds < 946684800ll || seconds >= 4102444800ll) {
    return false;
  }
  char text[15];
  if (!ftp_time_text(seconds, text)) {
    return false;
  }
  // Calendar formatter and RTC reader share UTC arithmetic. Packed BCD order:
  // seconds, minutes, hours, unused weekday, day, month, two-digit year.
  const unsigned positions[7] = {12, 10, 8, 0, 6, 4, 2};
  RtcTimeDate rtc;
  uint8_t *bytes = (uint8_t *)&rtc;
  for (unsigned i = 0; i < 7; ++i) {
    unsigned pos = positions[i];
    bytes[i] =
        i == 3 ? 0 : (uint8_t)((text[pos] - '0') * 16 + text[pos + 1] - '0');
  }
  bool written = MCU_setRtcTimeDate(&rtc);
  polled = false;
  clock_native_poll(now_ms);
  // A one-second rollover between write and read is legitimate.
  return written && valid_utc && cached_utc >= seconds &&
         cached_utc <= seconds + 1;
}
