/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "firmftp_config.h"
#include "saved_networks.h"
#include "wifi_credentials.h"

/** Private configuration and credential owners for one application core.
 * Zero-initialize in the FCRAM workspace before use; never copy this object to
 * produce diagnostics. Saved keys/failure order survive rescans and clean radio
 * restarts. Per-attempt material must be erased after auth and TCP/IP seeding.
 * Settings still contain secrets until the caller clears their consumed fields.
 */
typedef struct {
  FirmftpConfig settings;
  WifiConfig wifi;
  SavedNetworks saved;
  WifiAuthMaterial material;
  WifiCredentialResult credentials;
  RadioScanPlan scan_plan;
  uint32_t saved_error;
  bool saved_loaded;
} AppNetwork;

/** Borrowed synchronous UI/cancellation callbacks; none are retained.
 * Callbacks must not reenter credential preparation. All fields are required.
 */
typedef struct {
  EventLog *log;
  void (*stage)(const char *name, uint32_t result);
  void (*stage_error)(const char *name, uint32_t result);
  bool (*cancel)(void);
} AppNetworkHooks;

/** Prepare an attempt after parsing settings and copying settings.wifi to wifi.
 * Caller must first drain FTP/storage ownership. The native logger is paused
 * before a NAND read. An explicit SSID erases the saved cache and prepares
 * fresh material immediately; otherwise load/cache system profiles and reset
 * scan selection without generating entropy until an AP is selected. Returns
 * false on load/credential failure, with diagnostic result fields retained.
 */
bool app_network_prepare(AppNetwork *network, const AppNetworkHooks *hooks);

/** Borrow a selected cached profile, copy its paired Wi-Fi/IP configuration,
 * and obtain fresh per-attempt material. Does not modify the saved profile.
 * Native credential loading clears material on failure, including cancellation.
 */
bool app_network_select(AppNetwork *network,
                        const SavedNetwork *selected,
                        const AppNetworkHooks *hooks);

/** Rebuild and return the owned scan plan, borrowing persistent profile bytes.
 * Neither the plan nor its profiles may be mutated during a scan.
 */
const RadioScanPlan *app_network_scan_plan(AppNetwork *network);

/** Erase cached profiles/failure order on terminal exit or explicit override.
 * Does not erase settings/material or diagnostic results; those have separate
 * lifetimes. Call only after the scan/selection consumer has stopped.
 */
void app_network_forget_saved(AppNetwork *network);

/** Emit a bounded DEBUG summary after a scan, before credentials or failure
 * history change. Logs only slot/record, security, eligibility, peak RSSI and
 * selection; no SSID/BSSID/key material. Errors can describe an unsuccessful
 * or partial scan. Runs in application context without mutating network owners;
 * ordinary sink filters and file-queue backpressure apply.
 */
void app_network_log_scan(const AppNetwork *network,
                          EventLog *log,
                          RadioError result);
