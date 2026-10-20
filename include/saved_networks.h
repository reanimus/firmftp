/* SPDX-License-Identifier: GPL-3.0-or-later */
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
typedef struct {
  SavedNetwork networks[SAVED_NETWORK_MAX];
  unsigned count, skipped;
  unsigned selected;  // count means no compatible scanned AP selected yet.
} SavedNetworks;

/** Parse the three CFG Wi-Fi blocks; unsupported/invalid slots are skipped.
 * Enabled WPA/WPA2 AES/TKIP records retain cached PMKs; WEP retains the raw
 * key. Output includes secrets, must be wiped by its owner. No proxy/DNS/other
 * system data is retained or logged. */
SystemSaveError saved_networks_parse(const uint8_t *config,
                                     size_t size,
                                     SavedNetworks *out);
/** Observe using the production RSN/BSSID filter. Strongest eligible AP wins;
 * equal RSSI prefers the earlier saved slot/record, independent of event order.
 * Caller prepares connection and sets selected=count before every scan. */
void saved_networks_observe(SavedNetworks *saved,
                            WifiSession *connection,
                            const uint8_t *packet,
                            size_t size);
/** Native caller pauses/drains file logging first. Reads only the system config
 * save via ARM9; drains IPC even on cancellation, erases all intermediate data.
 */
uint32_t saved_networks_load_native(const char *key_path,
                                    SavedNetworks *out,
                                    bool (*cancel)(void));
