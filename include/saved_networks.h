/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "system_save.h"
#include "wifi_session.h"

enum {
  SAVED_NETWORK_MAX = 6
};
typedef struct {
  WifiConfig wifi;
  NetIpConfig ip;
  uint8_t pmk[32];
  uint8_t wep_key[16];
  uint8_t slot, record;
} SavedNetwork;
/** Non-secret observations from one scan; only fully eligible frames count.
 * Peak RSSI matches the selector's best-observed-sample policy, not an average.
 */
typedef struct {
  uint32_t eligible_events;
  int16_t peak_rssi;
} SavedNetworkScan;
typedef struct {
  SavedNetwork networks[SAVED_NETWORK_MAX];
  unsigned count, skipped;
  unsigned selected;  // count means no compatible scanned AP selected yet.
  // Zero means unfailed. Positive ranks form a bounded oldest-first retry
  // queue.
  uint8_t failure_order[SAVED_NETWORK_MAX];
  SavedNetworkScan scan[SAVED_NETWORK_MAX];
} SavedNetworks;

/** Parse the three CFG Wi-Fi blocks; unsupported/invalid slots are skipped.
 * Enabled WPA/WPA2 AES/TKIP records retain cached PMKs; WEP retains the raw
 * key; Open retains no key. Output includes secrets, must be wiped by its
 * owner. No proxy/DNS/other system data is retained or logged. */
SystemSaveError saved_networks_parse(const uint8_t *config,
                                     size_t size,
                                     SavedNetworks *out);
/** Observe using the production security/BSSID filter. Unfailed WPA2, WPA,
 * then WEP and Open profiles precede failed profiles. Within a security tier,
 * strongest RSSI wins, then saved slot/record order. Failed profiles retry
 * oldest first. Caller prepares connection, clears scan[] and sets
 * selected=count before every scan; failure history survives scans. Credentials
 * and IP settings remain paired. */
void saved_networks_observe(SavedNetworks *saved,
                            WifiSession *connection,
                            const uint8_t *packet,
                            size_t size);
/** Record the selected profile's completed attempt. Reaching service clears
 * its failure status; recoverable join/auth/IP failures move it to the retry
 * queue's end. Cancellation, transport failures and post-service loss do not
 * penalize a profile. No allocation, credentials, logging or I/O is involved.
 */
void saved_networks_result(SavedNetworks *saved,
                           WifiSessionError error,
                           bool served);
/** Native caller pauses/drains file logging first. Reads only the system config
 * save via ARM9; drains IPC even on cancellation, erases all intermediate data.
 */
uint32_t saved_networks_load_native(const char *key_path,
                                    SavedNetworks *out,
                                    bool (*cancel)(void));
