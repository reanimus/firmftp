/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "../../source/arm11/ui_status_native.c"

static unsigned battery_reads, power_reads, space_reads, polls;
static bool read_ok = true, rtc_ok = true, busy;
static uint32_t pending_command, pending_mcu_events;
static uint8_t percent = 75, power_status = 0x18;
static bool power_ok = true;
static int64_t utc = 3600;
static StorageSpace reply = {
    .total_bytes = 32ull << 30, .free_bytes = 20ull << 30, .valid = 3};
bool MCU_readRegArray(McuReg reg, void *out, u32 bytes) {
  assert(bytes == 1);
  if (reg == MCU_REG_EX_HW_STAT) {
    *(uint8_t *)out = power_status;
    ++power_reads;
    return power_ok;
  }
  assert(reg == MCU_REG_BATT_LEVEL);
  *(uint8_t *)out = percent;
  ++battery_reads;
  return read_ok;
}
u32 MCU_getIrqs(u32 mask) {
  assert(mask == (MCU_IRQ_BATT_CHARGE_START | MCU_IRQ_BATT_CHARGE_STOP));
  assert(!(DEFAULT_MCU_IRQ_MASK & mask));  // Already enabled by the donor.
  u32 result = pending_mcu_events & mask;
  pending_mcu_events &= ~mask;
  return result;
}
bool clock_native_utc(int64_t *seconds) {
  *seconds = utc;
  return rtc_ok;
}
bool PXI_beginCmd(u32 command, const u32 *words, u32 count) {
  if (busy) {
    return false;
  }
  if (command == IPC_CMD9_FSPACE) {
    assert(count == 2 && words[0] == (uint32_t)(uintptr_t)&space_reply &&
           words[1] == 32);
    assert(!((uintptr_t)&space_reply & 31));
    space_reply = reply;
    ++space_reads;
  } else {
    assert(!"Unexpected storage command: telemetry must never scan via IPC");
  }
  pending_command = command;
  busy = true;
  polls = 0;
  return true;
}
bool PXI_pollCmd(u32 *result) {
  assert(busy);
  if (++polls < 4) {
    return false;
  }
  *result = 0;
  busy = false;
  return true;
}
int main(void) {
  assert(!ui_status_native_prepare_space());
  assert(!busy && space_reads == 1);
  AppUiSystemStatus status;
  ui_status_native_sample(0, -480, false, &status);
  assert(status.battery_valid && status.battery_percent == 75 &&
         status.charging);
  assert(status.clock_valid && status.minute_of_day == 17 * 60);
  assert(status.storage_total_valid && status.storage_used_valid);
  assert(status.storage_used_bytes == 12ull << 30);
  ui_status_native_sample(4999, 0, false, &status);
  assert(battery_reads == 1 && power_reads == 1 && space_reads == 1);
  power_status = 8;  // Adapter present, battery full/not charging.
  read_ok = false;
  rtc_ok = false;
  ui_status_native_sample(5000, 0, false, &status);
  assert(!status.battery_valid && !status.clock_valid && space_reads == 1);
  assert(status.charging && power_reads == 1);  // No event: cached status.
  power_status = 0x18;
  read_ok = true;
  percent = 0;
  rtc_ok = true;
  utc = -1;
  ui_status_native_sample(10000, 0, true, &status);
  assert(status.battery_valid && !status.battery_percent && status.charging);
  power_ok = false;  // Battery polling must not read charging status.
  assert(status.minute_of_day == 1439 && space_reads == 2);
  percent = 255;
  reply.free_bytes = reply.total_bytes + 1;
  ui_status_native_sample(15000, 0, true, &status);
  assert(!status.battery_valid && !status.storage_used_valid &&
         status.charging && power_reads == 1);
  power_ok = true;
  power_status = 0;
  reply.valid = 0;
  ui_status_native_sample(UINT32_MAX - 1000, 0, true, &status);
  assert(status.charging && power_reads == 1);
  unsigned reads = battery_reads;
  ui_status_native_sample(3998, 0, true, &status);
  assert(battery_reads == reads);
  ui_status_native_sample(3999, 0, true, &status);
  assert(battery_reads == reads + 1 && !status.storage_total_valid);
  busy = true;
  unsigned previous_polls = polls;
  ui_status_native_sample(9000, 0, true, &status);
  assert(busy && polls == previous_polls);
  busy = false;
  // Interrupt notification refreshes only charging status within the next
  // UI sample, without waiting five seconds or consuming unrelated events.
  percent = 75;
  power_status = 0x18;
  pending_mcu_events =
      MCU_IRQ_BATT_CHARGE_START | MCU_IRQ_HOME_PRESS | MCU_IRQ_LCD_POWER_OFF;
  reads = power_reads;
  unsigned previous_battery_reads = battery_reads;
  unsigned previous_space_reads = space_reads;
  ui_status_native_sample(10000, 0, false, &status);
  assert(status.charging && power_reads == reads + 1);
  assert(pending_mcu_events == (MCU_IRQ_HOME_PRESS | MCU_IRQ_LCD_POWER_OFF));
  power_status = 0;
  pending_mcu_events |= MCU_IRQ_BATT_CHARGE_STOP;
  ui_status_native_sample(10250, 0, false, &status);
  assert(!status.charging && power_reads == reads + 2);
  // No repeat reads for an already consumed event or an unrelated pending one.
  ui_status_native_sample(10500, 0, false, &status);
  assert(power_reads == reads + 2 && space_reads == previous_space_reads &&
         battery_reads == previous_battery_reads);
  // A quick unplug/replug can coalesce both bits. Current status wins.
  power_status = 0x18;
  pending_mcu_events |= MCU_IRQ_BATT_CHARGE_START | MCU_IRQ_BATT_CHARGE_STOP;
  ui_status_native_sample(10750, 0, false, &status);
  assert(status.charging && power_reads == reads + 3);
  power_status = 8;  // Charging can stop with the adapter still attached.
  pending_mcu_events |= MCU_IRQ_BATT_CHARGE_STOP;
  ui_status_native_sample(11000, 0, false, &status);
  assert(!status.charging && power_reads == reads + 4);
  power_status = 0x18;
  pending_mcu_events |= MCU_IRQ_BATT_CHARGE_START;
  power_ok = false;
  ui_status_native_sample(11250, 0, false, &status);
  assert(!status.charging &&
         !status.battery_valid);  // Percentage stays cached.
  power_ok = true;
  ui_status_native_sample(16249, 0, false, &status);
  assert(!status.charging && power_reads == reads + 5);
  assert(status.battery_valid && status.battery_percent == 75);
  // Periodic battery reads never retry charging status. Another notification
  // (or a new boot) is required after a failed status read.
  ui_status_native_sample(16250, 0, false, &status);
  assert(!status.charging && power_reads == reads + 5);
  assert(battery_reads == previous_battery_reads + 1);
  pending_mcu_events |= MCU_IRQ_BATT_CHARGE_START;
  ui_status_native_sample(16500, 0, false, &status);
  assert(status.charging && power_reads == reads + 6);
  assert(battery_reads == previous_battery_reads + 1);
  assert(pending_mcu_events == (MCU_IRQ_HOME_PRESS | MCU_IRQ_LCD_POWER_OFF));
  reply.dirty_on_mount = 1;
  assert(ui_status_native_prepare_space());
  puts(
      "UI telemetry: cached SD ownership without scan IPC, clock offsets "
      "and event-driven charging/battery validity PASS");
}
