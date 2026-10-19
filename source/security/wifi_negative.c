/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wifi_session.h"
#include <string.h>

bool wifi_absent_config(WifiConfig *out, const WifiConfig *configured) {
  if (!out || out == configured) {
    return false;
  }
  memset(out, 0, sizeof(*out));
  if (!configured || !configured->ssid_length || configured->ssid_length > 32) {
    return false;
  }
  static const uint8_t absent[] = "firmftp-M3-absent-network-test-1";
  _Static_assert(sizeof(absent) - 1 == 32, "Absent SSID length");
  out->allow_log_write = configured->allow_log_write;
  out->ssid_length = 32;
  memcpy(out->ssid, absent, 32);
  // A coincidentally identical configured name still gets a different test
  // target. Any over-the-air match remains a failed experiment, never a
  // reason to authenticate or to manufacture a no-AP result.
  if (configured->ssid_length == 32 &&
      !memcmp(configured->ssid, out->ssid, 32)) {
    out->ssid[31] = '2';
  }
  return true;
}

bool wifi_absent_rejected(const RadioResult *scan, const WifiSession *known) {
  if (!scan || !known) {
    return false;
  }
  const WifiSessionResult *connection_result = &known->result;
  return scan->error == RADIO_AP_NOT_FOUND &&
         scan->stage == RADIO_SCAN_COMPLETE && scan->verified_blobs == 4 &&
         scan->htc_ready && scan->wmi_ready && scan->channels_ready &&
         scan->scan_done && !scan->scan_status && scan->channel_count &&
         scan->channel_count <= RADIO_CHANNELS && scan->ap_count &&
         scan->ap_count <= RADIO_AP_MAX && scan->bss_events &&
         !scan->target_count && connection_result->mac_seen &&
         connection_result->profile_known && connection_result->selected &&
         connection_result->security_compatible &&
         connection_result->bss_matches && !known->auth && !known->dhcp_probe &&
         !known->tcp_probe && !known->auth_rejection_probe &&
         !connection_result->error && !connection_result->associated &&
         !connection_result->eapol_m1 && !connection_result->last_command &&
         !connection_result->control_frames &&
         !connection_result->data_frames &&
         !connection_result->data_tx_frames &&
         !connection_result->data_tx_bytes &&
         !connection_result->keys_submitted &&
         !connection_result->sync_submitted;
}

bool wifi_bad_pmk_init(WifiSession *connection,
                       const uint8_t pmk[32],
                       const uint8_t nonce[32]) {
  if (!connection || !connection->auth) {
    return false;
  }
  wifi_auth_clear(connection->auth);
  connection->auth_rejection_probe = false;
  connection->result.bad_pmk_substituted = false;
  connection->dhcp_probe = connection->tcp_probe = false;
  if (!pmk || !nonce) {
    return false;
  }
  unsigned original = 0;
  for (unsigned i = 0; i < 32; ++i) {
    original |= pmk[i];
  }
  if (!original) {
    return false;
  }
  uint8_t wrong[32];
  memcpy(wrong, pmk, 32);
  wrong[0] ^= 1;
  unsigned nonzero = 0;
  for (unsigned i = 0; i < 32; ++i) {
    nonzero |= wrong[i];
  }
  if (!nonzero) {
    wrong[0] = 2; /* Preserve a nonzero, provably different PMK. */
  }
  bool ok = wifi_auth_init(connection->auth, wrong, nonce);
  wifi_secret_clear(wrong, sizeof(wrong));
  connection->auth_rejection_probe = ok;
  connection->result.bad_pmk_substituted = ok;
  return ok;
}

bool wifi_bad_pmk_rejected(const WifiSession *connection) {
  if (!connection || !connection->auth || !connection->auth_rejection_probe ||
      !connection->result.bad_pmk_substituted) {
    return false;
  }
  const WifiSessionResult *connection_result = &connection->result;
  const WifiAuthResult *a = &connection->auth->result;
  if (!connection_result->associated || !connection_result->eapol_m1 ||
      !a->m2_submitted || a->m3_verified || a->m4_submitted || a->keys_ready ||
      a->key_mask || connection_result->keys_submitted ||
      connection_result->sync_submitted) {
    return false;
  }
  // Only observed authentication failures qualify. Never relabel absent AP,
  // cancellation, framing/transport failure or a successful MIC as a pass.
  // A timeout on a normal run does not identify an incorrect password.
  return connection_result->error == WIFI_AUTH_TIMEOUT ||
         (connection_result->error == WIFI_DISCONNECTED &&
          connection_result->disconnect_valid) ||
         (connection_result->error == WIFI_AUTH_FAILED &&
          (a->error == WIFI_AUTH_MIC || a->error == WIFI_AUTH_RETRY_LIMIT ||
           a->error == WIFI_AUTH_NONCE_CHANGED));
}
