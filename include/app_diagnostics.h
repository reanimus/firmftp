/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "event_log.h"
#include "app_lifecycle.h"
#include "wifi_credentials.h"

/**
 * Borrowed diagnostic view, valid only during app_diagnostics_log(). The caller
 * runs on the application owner and must not advance networking/storage while
 * it is being read. Result objects stay in their existing storage; neither
 * credentials nor whole transport/session objects are copied onto the stack.
 * Only the radio trace formatter needs the transport rather than its counters.
 * Recent attempts are supplied oldest first; their ring is owned by main.
 */
typedef struct {
  const char *build_id;
  const char *model;
  const char *network_mode;
  const SdioResult *sdio;
  const RadioTransport *transport;
  const RadioFirmware *firmware;
  const WifiSessionResult *connection;
  const WifiCredentialResult *credential;
  const WifiAuthResult *auth;
  const NetIpResult *ip;
  const FtpResult *ftp;
  const TcpDiagResult *tcp;
  const AppAttemptRecord *recent_attempts[RECOVERY_RECORDS];
  AppTransferTotals completed;
  uint64_t attempt_count;
  unsigned attempt_kept;
  uint64_t rescans;
  uint64_t restarts;
  uint32_t recovery_error;
  uint32_t firmware_io;
  uint32_t input_count;
  uint32_t ticks_per_ms;
  uint8_t failed_blob;
  bool config_read_ok;
  bool storage_ready;
  bool bootstrap_attempted;
  bool connection_attempted;
  bool ssid_configured;
  bool plaintext_credentials;
  bool writes_configured;
  bool writes_unlocked;
  int auth_state;
  bool auth_completed;
  uint32_t auth_dropped;
  uint32_t auth_queued_keys;
  uint32_t auth_queued_tx;
  size_t auth_heap_used;
  size_t auth_heap_high;
} AppDiagnostics;

/**
 * Append a synchronous, best-effort snapshot to the existing log sinks.
 * All pointers in snapshot must be valid for this call, and attempt_kept must
 * not exceed RECOVERY_RECORDS. No pointers are retained and no protocol work or
 * storage polling is performed. INFO emits totals; DEBUG emits the details.
 * Only an explicit manual request may set force to bypass sink level filters.
 * Reentrant snapshots are rejected by EventLog; a full file FIFO may drop
 * output under its existing diagnostic policy. Firmware hash failure ends
 * detail formatting with a warning while still closing the snapshot scope.
 */
void app_diagnostics_log(EventLog *log,
                         const AppDiagnostics *snapshot,
                         const char *reason,
                         bool force);
