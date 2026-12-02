/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "app_network.h"
#include "app_lifecycle.h"

/** Live attempt flags and terminal input/restart evidence, owned by main.
 * Flags remain visible to UI/diagnostic callbacks while the radio loop runs.
 */
typedef struct {
  RecoveryStep pending_restart;
  uint32_t recovery_error;
  bool bootstrap_attempted;
  bool connection_attempted;
} AppRadioState;

/** Borrowed application owners; no large state or credentials are copied.
 * Every pointer must remain valid until app_radio_run returns. The caller
 * keeps the actual owners in their existing boot-cleared FCRAM workspace.
 */
typedef struct {
  RadioTransport *transport;
  RadioFirmware *firmware;
  WifiSession *connection;
  WifiAuth *authentication;
  AppNetwork *network;
  AppLifecycle *lifecycle;
  AppRadioState *state;
} AppRadio;

/** Synchronous application services; all callbacks required, none retained.
 * record_attempt captures/drains ended owners before recovery decisions.
 * retry_wait remains cancellable and returns the measured wait. reload_settings
 * checks storage ownership before any I/O and prepares fresh credentials.
 * Callbacks may pump UI/logging, but must not reenter this loop or its owners.
 */
typedef struct {
  AppNetworkHooks network;
  void (*radio_stage)(RadioStage stage);
  void (*session_stage)(WifiSessionStage stage);
  bool (*record_attempt)(void);
  bool (*retry_wait)(RecoveryStep next, uint32_t *wait_ms);
  bool (*reload_settings)(void);
  uint64_t (*now_ms)(void);
} AppRadioHooks;

/** Consume material once for auth and TCP/IP seeding; always erase it before
 * returning. Saved profile keys have an independent cache lifetime. Failure
 * leaves teardown of the auth/TCP owners to the caller, as in app_radio_run.
 */
bool app_radio_authenticate(const AppRadio *app);

/** Run bootstrap, connection/service and in-place rescans within a live SDIO
 * session. All protocol work is synchronous in application context. Timed
 * retry waits and config I/O go through the native hooks. A restart decision
 * only sets state.pending_restart and returns; the outer owner must quiesce
 * SDIO, finalize the attempt and check cancellation before restarting.
 * Erases transient keys/configuration and packet/identity bytes on return.
 * Only a requested full restart retains the saved-profile cache.
 */
void app_radio_run(const AppRadio *app,
                   const AppRadioHooks *hooks,
                   const SdioLink *link,
                   const SdioResult *probe_result);
