/* SPDX-License-Identifier: GPL-3.0-only */
#include "ui_status_native.h"
#include "storage_space.h"
#include "clock_native.h"
#include "ftp_memory.h"
#include "ipc_arguments.h"
#include "platform.h"
#include "fs.h"
#include "drivers/pxi.h"
#include "arm11/drivers/mcu.h"
#include <string.h>

static FTP_WORK alignas(32) StorageSpace space_reply;
static StorageSpace cached_space;
static uint32_t battery_sample_ms, space_sample_ms;
static bool battery_sampled, space_sampled, battery_valid;
static uint8_t battery_percent;
static bool charging, charging_sampled;
static bool battery_alarm;

bool ui_status_native_enable_battery_alarm(void) {
  // libn3ds leaves the low-battery interrupt masked. Clear only that bit of
  // its default mask, so every interrupt the donor already delivers stays
  // enabled and no other source is added.
  return MCU_setIrqMask(DEFAULT_MCU_IRQ_MASK & ~MCU_IRQ_LOW_BATT);
}

bool ui_status_native_take_battery_alarm(void) {
  bool alarm = battery_alarm;
  battery_alarm = false;
  return alarm;
}

static void read_cached_space(void) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FSPACE)] = {0};
  ipc_set_buffer(arguments, 0, &space_reply, sizeof(space_reply));
  if (!PXI_beginCmd(
          IPC_CMD9_FSPACE, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FSPACE))) {
    return;  // An unrelated owner won the boundary; never consume its reply.
  }
  uint32_t result;
  while (!PXI_pollCmd(&result)) {
    // Cached memory only, under PXI's independent short-operation deadline.
  }
  if (!result) {
    cached_space = space_reply;
  } else {
    memset(&cached_space, 0, sizeof(cached_space));
  }
}

bool ui_status_native_prepare_space(void) {
  // Geometry and any already-known FSInfo count only; ARM9 counts unknown
  // usage incrementally without holding up startup or this IPC transaction.
  read_cached_space();
  return cached_space.dirty_on_mount != 0;
}

void ui_status_native_sample(uint32_t now,
                             int timezone_minutes,
                             bool refresh_storage,
                             AppUiSystemStatus *out) {
  if (!out) {
    return;
  }
  memset(out, 0, sizeof(*out));
  // libn3ds already enables charge-start/stop interrupts. firmftp reads pad
  // and touch directly, without hidScanInput(), so this module owns those two
  // events. The dispatcher retains all other HID/LCD bits. Coalesced charge
  // transitions prompt a status read, not an inferred state.
  uint32_t events = MCU_getIrqs(MCU_IRQ_BATT_CHARGE_START |
                                MCU_IRQ_BATT_CHARGE_STOP | MCU_IRQ_LOW_BATT);
  uint32_t charge_events =
      events & (MCU_IRQ_BATT_CHARGE_START | MCU_IRQ_BATT_CHARGE_STOP);
  if (events & MCU_IRQ_LOW_BATT) {
    // The MCU raises one interrupt for all three low-battery thresholds. Its
    // meaning depends on the level and charging state now, so read both
    // below instead of classifying a sample up to five seconds old.
    battery_alarm = true;
    battery_sampled = false;
    charging_sampled = false;
  }
  if (!battery_sampled || (uint32_t)(now - battery_sample_ms) >= 5000) {
    battery_sampled = true;
    battery_sample_ms = now;
    // The checked read distinguishes an I2C failure from a real 0% battery.
    battery_valid = MCU_readRegArray(MCU_REG_BATT_LEVEL, &battery_percent, 1) &&
                    battery_percent <= 100;
  }
  if (!charging_sampled || charge_events) {
    charging_sampled = true;
    // MCU 0x0f bit 4 is active charging; bit 3 only means an adapter is
    // present. Read status directly, but leave interrupt-register reads to
    // the shared MCU dispatcher. See GBATEK's MCU Power Status Flags table.
    uint8_t power_status = 0;
    charging = MCU_readRegArray(MCU_REG_EX_HW_STAT, &power_status, 1) &&
               (power_status & (1u << 4));
  }
  out->battery_valid = battery_valid;
  out->battery_percent = battery_percent;
  out->charging = charging;
  int64_t utc;
  if (clock_native_utc(&utc)) {
    // Reduce before adding the offset; signed modulo handles times before 1970.
    int64_t local = (utc % 86400 + (int64_t)timezone_minutes * 60) % 86400;
    if (local < 0) {
      local += 86400;
    }
    out->clock_valid = true;
    out->minute_of_day = (uint16_t)(local / 60);
  }
  if (refresh_storage &&
      (!space_sampled || (uint32_t)(now - space_sample_ms) >= 5000)) {
    space_sampled = true;
    space_sample_ms = now;
    read_cached_space();
  }
  out->storage_total_valid = (cached_space.valid & STORAGE_SPACE_TOTAL_VALID) &&
                             cached_space.total_bytes;
  out->storage_total_bytes = cached_space.total_bytes;
  out->storage_used_valid = out->storage_total_valid &&
                            (cached_space.valid & STORAGE_SPACE_FREE_VALID) &&
                            cached_space.free_bytes <= cached_space.total_bytes;
  if (out->storage_used_valid) {
    out->storage_used_bytes =
        cached_space.total_bytes - cached_space.free_bytes;
  }
}
