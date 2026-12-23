/* SPDX-License-Identifier: GPL-3.0-only */
#include "battery_guard.h"
#include <assert.h>
#include <stddef.h>
#include <stdio.h>

static const BatteryPolicy both = {true, true};
static const BatteryPolicy lock_only = {true, false};
static const BatteryPolicy drain_only = {false, true};
static const BatteryPolicy neither = {false, false};

static BatteryGuardAction update(BatteryGuard *guard,
                                 unsigned percent,
                                 bool alarm,
                                 bool charging,
                                 const BatteryPolicy *policy) {
  const BatteryReading reading = {
      .valid = true, .percent = percent, .charging = charging, .alarm = alarm};
  return battery_guard_update(guard, &reading, policy);
}

// A guard that has already seen an ordinary reading, so only alarms act.
static BatteryGuard running(void) {
  BatteryGuard guard = {0};
  assert(update(&guard, 60, false, false, &both) == BATTERY_GUARD_NONE);
  assert(guard.discharging && !guard.locked && !guard.critical);
  return guard;
}

int main(void) {
  BatteryGuard guard = {0};
  const BatteryReading reading = {.valid = true, .percent = 0, .alarm = true};
  assert(battery_guard_update(NULL, &reading, &both) == BATTERY_GUARD_NONE);
  assert(battery_guard_update(&guard, NULL, &both) == BATTERY_GUARD_NONE);
  assert(battery_guard_update(&guard, &reading, NULL) == BATTERY_GUARD_NONE);
  assert(!guard.discharging && !guard.locked && !guard.critical);

  // The 5% alarm locks at the levels either register description can report
  // (5 or 6) and their neighbours. The 10% alarm (10 or 11) only warns.
  for (unsigned percent = 3; percent <= 7; ++percent) {
    guard = running();
    assert(update(&guard, percent, true, false, &both) == BATTERY_GUARD_LOCK);
    assert(guard.locked && !guard.critical);
    // Reported once; a repeated alarm or further drain adds nothing.
    assert(update(&guard, percent, true, false, &both) == BATTERY_GUARD_NONE);
    assert(update(&guard, 3, false, false, &both) == BATTERY_GUARD_NONE);
  }
  for (unsigned percent = 8; percent <= 12; ++percent) {
    guard = running();
    assert(update(&guard, percent, true, false, &both) == BATTERY_GUARD_NONE);
    assert(!guard.locked);
  }

  // Polling alone never acts once running: only the MCU's alarm does.
  guard = running();
  for (unsigned percent = 10; percent-- > 0;) {
    assert(update(&guard, percent, false, false, &both) == BATTERY_GUARD_NONE);
  }
  assert(!guard.locked && !guard.critical);

  // No interrupt reports a threshold already crossed when discharging began,
  // so the first such reading applies the lock at 5% or below, and only it.
  guard = (BatteryGuard){0};
  assert(update(&guard, 5, false, false, &both) == BATTERY_GUARD_LOCK);
  guard = (BatteryGuard){0};
  assert(update(&guard, 6, false, false, &both) == BATTERY_GUARD_NONE);
  assert(update(&guard, 4, false, false, &both) == BATTERY_GUARD_NONE);
  guard = (BatteryGuard){0};
  assert(update(&guard, 0, false, false, &both) == BATTERY_GUARD_LOCK &&
         !guard.critical);
  // Launched on the charger, then unplugged while still low.
  guard = (BatteryGuard){0};
  assert(update(&guard, 3, false, true, &both) == BATTERY_GUARD_NONE);
  assert(update(&guard, 3, false, false, &both) == BATTERY_GUARD_LOCK);
  assert(update(&guard, 3, false, false, &both) == BATTERY_GUARD_NONE);
  // An unreadable first level defers that check to the first valid reading.
  guard = (BatteryGuard){0};
  const BatteryReading unreadable = {.valid = false, .percent = 0};
  assert(battery_guard_update(&guard, &unreadable, &both) ==
         BATTERY_GUARD_NONE);
  assert(!guard.discharging);
  assert(update(&guard, 4, false, false, &both) == BATTERY_GUARD_LOCK);

  // Charging suppresses the lock and releases it once; the next alarm while
  // discharging locks again.
  guard = running();
  assert(update(&guard, 5, true, true, &both) == BATTERY_GUARD_NONE);
  assert(update(&guard, 5, true, false, &both) == BATTERY_GUARD_LOCK);
  assert(update(&guard, 5, false, true, &both) == BATTERY_GUARD_UNLOCK);
  assert(update(&guard, 6, false, true, &both) == BATTERY_GUARD_NONE);
  assert(update(&guard, 6, false, false, &both) == BATTERY_GUARD_NONE);
  assert(!guard.locked);
  assert(update(&guard, 5, true, false, &both) == BATTERY_GUARD_LOCK);
  // Removing the charger before the battery recovered locks again at once.
  assert(update(&guard, 4, false, true, &both) == BATTERY_GUARD_UNLOCK);
  assert(update(&guard, 4, false, false, &both) == BATTERY_GUARD_LOCK);
  // Turning the option off releases the lock and ignores later alarms.
  assert(update(&guard, 5, false, false, &drain_only) == BATTERY_GUARD_UNLOCK);
  assert(update(&guard, 5, true, false, &drain_only) == BATTERY_GUARD_NONE);
  assert(update(&guard, 5, true, false, &neither) == BATTERY_GUARD_NONE);

  // The 0% alarm (0 or 1, and the neighbouring 2) requests cleanup once.
  for (unsigned percent = 0; percent <= 2; ++percent) {
    guard = running();
    assert(update(&guard, percent, true, false, &both) ==
           BATTERY_GUARD_CRITICAL);
    assert(guard.critical);
    assert(update(&guard, 0, true, false, &both) == BATTERY_GUARD_NONE);
    assert(update(&guard, 0, false, true, &both) == BATTERY_GUARD_NONE);
    guard = running();
    assert(update(&guard, percent, true, false, &drain_only) ==
           BATTERY_GUARD_CRITICAL);
    // With cleanup disabled the same alarm still locks, if that is enabled.
    guard = running();
    assert(update(&guard, percent, true, false, &lock_only) ==
           BATTERY_GUARD_LOCK);
    assert(!guard.critical);
    guard = running();
    assert(update(&guard, percent, true, false, &neither) ==
           BATTERY_GUARD_NONE);
    // Charging, or a level with no alarm, never powers the console off.
    // Removing the charger that low only applies the write lock.
    guard = running();
    assert(update(&guard, percent, true, true, &both) == BATTERY_GUARD_NONE);
    assert(update(&guard, percent, false, false, &both) == BATTERY_GUARD_LOCK);
    assert(update(&guard, percent, false, false, &both) == BATTERY_GUARD_NONE);
    assert(!guard.critical);
  }
  guard = running();
  assert(update(&guard, 3, true, false, &both) == BATTERY_GUARD_LOCK &&
         !guard.critical);

  // An alarm whose level could not be read locks but is never critical.
  guard = running();
  const BatteryReading blind = {.valid = false, .percent = 0, .alarm = true};
  assert(battery_guard_update(&guard, &blind, &both) == BATTERY_GUARD_LOCK);
  assert(!guard.critical);
  guard = running();
  assert(battery_guard_update(&guard, &blind, &drain_only) ==
         BATTERY_GUARD_NONE);
  assert(!guard.critical && !guard.locked);
  const BatteryReading blind_charging = {
      .valid = false, .charging = true, .alarm = true};
  guard = running();
  assert(battery_guard_update(&guard, &blind_charging, &both) ==
         BATTERY_GUARD_NONE);
  puts(
      "Battery guard: alarm thresholds, discharge-start check, charging "
      "release, options and single critical request PASS");
  return 0;
}
