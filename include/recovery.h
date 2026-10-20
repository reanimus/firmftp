/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "wifi_session.h"
#define RECOVERY_RECORDS 16u
// No service/outage lifetime cap. Attempts remain individually bounded and
// cancellable; the caller must drain all owners before retrying.
typedef enum {
  RECOVERY_STOP,
  RECOVERY_RESCAN,
  RECOVERY_RESTART
} RecoveryAction;

typedef struct {
  RecoveryAction action;
  uint32_t wait_ms;
} RecoveryStep;

typedef struct {
  uint64_t retries;
  uint64_t restarts;
  unsigned backoff;
} Recovery;

/** Reset retry delay after a usable connection; preserve lifetime counters. */
void recovery_online(Recovery *recovery);

/**
 * Choose the next attempt from the completed bootstrap/session result.
 * `clean` must attest that previous owners drained safely. Recoverable network
 * absence retries indefinitely, with a capped delay. Unsafe teardown, invalid
 * firmware and unrecognized errors return RECOVERY_STOP instead of guessing.
 */
RecoveryStep recovery_next(Recovery *recovery,
                           RadioError boot,
                           WifiSessionError session,
                           RadioError transport,
                           bool clean);

/** Check live owners after teardown. Historical I/O errors and retained files
 * are diagnostic outcomes, not ownership. storage_safe must separately attest
 * that no native request or failed-close handle remains. No mutation or I/O. */
bool recovery_owners_drained(bool served,
                             const FtpResult *ftp,
                             const NetIpResult *ip,
                             size_t auth_heap_bytes,
                             bool storage_safe);
