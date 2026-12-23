/* SPDX-License-Identifier: GPL-3.0-only */
#include "battery_guard.h"

BatteryGuardAction battery_guard_update(BatteryGuard *guard,
                                        const BatteryReading *reading,
                                        const BatteryPolicy *policy) {
  if (!guard || !reading || !policy || guard->critical) {
    return BATTERY_GUARD_NONE;
  }
  bool discharging = !reading->charging;
  if (reading->alarm && discharging && reading->valid &&
      policy->drain_enabled && reading->percent <= kBatteryCriticalPercent) {
    guard->critical = true;
    return BATTERY_GUARD_CRITICAL;
  }

  bool was_locked = guard->locked;
  if (!policy->lock_enabled || reading->charging) {
    guard->locked = false;
  } else {
    // An unreadable level after an alarm is treated as low: a spurious lock
    // costs one local unlock, while a missed one risks an interrupted write.
    bool alarm_low =
        reading->alarm &&
        (!reading->valid || reading->percent <= kBatteryLockPercent);
    bool began_low = !guard->discharging && reading->valid &&
                     reading->percent <= kBatteryDischargeLockPercent;
    if (alarm_low || began_low) {
      guard->locked = true;
    }
  }
  if (reading->charging) {
    guard->discharging = false;
  } else if (reading->valid) {
    guard->discharging = true;
  }
  if (guard->locked == was_locked) {
    return BATTERY_GUARD_NONE;
  }
  return guard->locked ? BATTERY_GUARD_LOCK : BATTERY_GUARD_UNLOCK;
}
