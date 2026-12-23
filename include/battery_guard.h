/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>

// Low-battery storage policy. Pure state with no hardware access: the ARM11
// application owner supplies checked MCU readings and applies the returned
// action. FAT updates are not power-loss atomic, so new writes stop before the
// battery is exhausted and accepted work is closed before the MCU cuts power.
//
// The MCU raises one low-battery interrupt as the level falls through three
// thresholds while discharging. Pinned libn3ds documents 10, 5 and 0 percent;
// GBATEK lists 11, 6 and 1. The level read after an interrupt therefore
// selects the nearest threshold instead of requiring one exact value.
enum {
  // Highest reading attributed to the 5% alarm rather than the 10% warning.
  kBatteryLockPercent = 7,
  // Highest reading attributed to the 0% alarm rather than the 5% alarm.
  kBatteryCriticalPercent = 2,
  // No interrupt reports a threshold that was already crossed when
  // discharging began, at launch or when the charger was removed. Apply the
  // write lock to that first reading at or below the documented 5% level.
  kBatteryDischargeLockPercent = 5
};

typedef struct {
  bool discharging;  // A valid reading since launch or charging saw no charge.
  bool locked;       // New mutations stay refused until charging or disabled.
  bool critical;     // Latched: emergency cleanup was requested once.
} BatteryGuard;

typedef struct {
  bool valid;        // Checked MCU level read succeeded; percent is 0..100.
  unsigned percent;  // Meaningful only when valid.
  bool charging;     // Checked MCU charging state; false if that read failed.
  bool alarm;        // MCU low-battery interrupt arrived since the last call.
} BatteryReading;

typedef struct {
  bool lock_enabled;   // low_battery_lock
  bool drain_enabled;  // critical_battery_drain
} BatteryPolicy;

typedef enum {
  BATTERY_GUARD_NONE,
  // Refuse new mutations. Accepted operations keep their authorization.
  BATTERY_GUARD_LOCK,
  // The lock no longer applies. Write protection still needs a local unlock.
  BATTERY_GUARD_UNLOCK,
  // Stop accepting work, close accepted storage and power off now.
  BATTERY_GUARD_CRITICAL
} BatteryGuardAction;

/**
 * Evaluate one reading in application context. Returns at most one action;
 * LOCK and UNLOCK report transitions only, and CRITICAL is returned once.
 *
 * Only an interrupt can request the critical action: the MCU owns that
 * decision, and a polled level alone never powers the console off. An
 * interrupt whose level could not be read locks writes but is never critical.
 * Charging releases the lock and suppresses both actions.
 */
BatteryGuardAction battery_guard_update(BatteryGuard *guard,
                                        const BatteryReading *reading,
                                        const BatteryPolicy *policy);
