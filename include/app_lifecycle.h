/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "recovery.h"

/** Completed attempt counters; storage and ring ownership stay with main. */
typedef struct {
  uint64_t started;
  uint64_t ended;
  uint64_t ready;
  uint32_t wait_ms;
  RecoveryAction kind;
  SdioError radio;
  RadioError boot;
  WifiSessionError session;
  bool served;
  bool clean;
  FtpResult ftp;
  uint32_t mem_high;
  uint32_t pbuf_high;
  uint32_t tcp_high;
  uint32_t segments_high;
  uint32_t auth_high;
} AppAttemptRecord;

typedef struct {
  uint64_t uploads;
  uint64_t transfers;
  uint64_t written;
  uint64_t synced;
  uint64_t acked;
} AppTransferTotals;

/** Borrowed owner results captured after an attempt stops; no I/O callbacks. */
typedef struct {
  uint64_t ended_ms;
  SdioError radio;
  RadioError boot;
  WifiSessionError session;
  const FtpResult *ftp;
  const NetIpResult *ip;
  size_t auth_heap_used;
  uint32_t auth_heap_high;
  bool storage_safe;
} AppAttemptOutcome;

/**
 * Application-owned attempt history, retry policy and completed transfer
 * totals. Zero initialize once at boot, never at reconnect. Native main keeps
 * this in its boot-cleared FCRAM workspace. No IRQ or cross-CPU access is
 * permitted. Fields are exposed for diagnostics; mutate through the lifecycle
 * functions.
 */
typedef struct {
  AppAttemptRecord history[RECOVERY_RECORDS];
  AppTransferTotals completed;
  Recovery recovery;
  uint64_t count;
  unsigned kept;
  struct {
    uint64_t started_ms;
    uint64_t ready_ms;
    uint32_t wait_ms;
    RecoveryAction kind;
    bool served;
  } current;
} AppLifecycle;

/** Start a bootstrap/rescan attempt without clearing history, totals or
 * backoff. wait_ms is the measured preceding wait; RECOVERY_STOP denotes
 * initial startup in the existing diagnostic format. Call once before each
 * actual attempt. */
void app_lifecycle_begin(AppLifecycle *lifecycle,
                         uint64_t now_ms,
                         RecoveryAction kind,
                         uint32_t wait_ms);

/** Mark FTP ready and reset retry backoff. Return true only on the first ready
 * notification in an attempt; later key-update notifications preserve its time.
 */
bool app_lifecycle_online(AppLifecycle *lifecycle, uint64_t now_ms);

/**
 * Record an ended attempt exactly once. Both borrowed result pointers must be
 * valid until return. Only attempts that served FTP contribute transfer totals;
 * failed joins cannot inherit the preceding service's counters. Clean ownership
 * is checked using the existing recovery policy, independently of I/O outcomes.
 * Returns a borrowed record, invalidated when its bounded history slot is
 * reused.
 */
const AppAttemptRecord *app_lifecycle_record(AppLifecycle *lifecycle,
                                             const AppAttemptOutcome *outcome);

/** Oldest-first completed record, or NULL if index is outside retained history.
 */
const AppAttemptRecord *app_lifecycle_recent(const AppLifecycle *lifecycle,
                                             unsigned index);

/** Choose the next step from the latest completed attempt, advancing the
 * existing bounded backoff. Call once per decision, after local cancellation
 * checks. An empty history or unsafe cleanup stops; this never runs a retry. */
RecoveryStep app_lifecycle_next(AppLifecycle *lifecycle,
                                RadioError transport_error);

/** Finalize the latest record after the outer SDIO owner returns. Its final
 * error replaces the preliminary value; failed quiesce can only revoke clean
 * status. This does not retroactively change an already selected retry step. */
void app_lifecycle_quiesced(AppLifecycle *lifecycle,
                            SdioError radio,
                            bool quiesced);
