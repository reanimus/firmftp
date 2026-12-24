/* SPDX-License-Identifier: GPL-3.0-only */
#include "wifi_session.h"
#include "net_ip.h"
#include <string.h>

static uint16_t le16(const uint8_t *p) {
  return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}

static uint16_t be16(const uint8_t *p) {
  return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static uint32_t le32(const uint8_t *p) {
  return le16(p) | (uint32_t)le16(p + 2) << 16;
}

static bool suite(const uint8_t *p, uint8_t type, bool wpa1) {
  const uint8_t *oui = wpa1 ? (const uint8_t[]){0, 0x50, 0xf2}
                            : (const uint8_t[]){0, 0x0f, 0xac};
  return !memcmp(p, oui, 3) && p[3] == type;
}

static bool frequency(uint16_t f) {
  return f >= 2412 && f <= 2472 && !((f - 2412) % 5);
}

static bool nonzero(const uint8_t *p, size_t n) {
  unsigned v = 0;
  for (size_t i = 0; i < n; ++i) {
    v |= p[i];
  }
  return v != 0;
}

// Parse bounded WPA/RSN suite lists. Selection applies explicit policy below.
static bool security_ie_parse(const uint8_t *p,
                              size_t n,
                              bool wpa1,
                              WifiRsn *out) {
  if (!out) {
    return false;
  }
  memset(out, 0, sizeof(*out));
  WifiRsn r = {0};
  if (!p || n < 18 || n > 255 || le16(p) != 1) {
    return false;
  }
  r.ccmp_group = suite(p + 2, 4, wpa1);
  r.tkip_group = suite(p + 2, 2, wpa1);
  size_t at = 6;
  unsigned count = le16(p + at);
  at += 2;
  if (!count || count > 16 || count > (n - at) / 4) {
    return false;
  }
  for (unsigned i = 0; i < count; ++i, at += 4) {
    r.ccmp_pairwise |= suite(p + at, 4, wpa1);
    r.tkip_pairwise |= suite(p + at, 2, wpa1);
  }
  if (n - at < 2) {
    return false;
  }
  count = le16(p + at);
  at += 2;
  if (!count || count > 16 || count > (n - at) / 4) {
    return false;
  }
  for (unsigned i = 0; i < count; ++i, at += 4) {
    r.psk |= suite(p + at, 2, wpa1);
  }
  if (at < n) {
    if (n - at < 2) {
      return false;
    }
    r.capabilities = le16(p + at);
    at += 2;
    r.mfpr = !wpa1 && (r.capabilities & 0x40) != 0;
    r.mfpc = !wpa1 && (r.capabilities & 0x80) != 0;
    if (r.mfpr && !r.mfpc) {
      return false;
    }
  }
  if (at < n) {
    if (wpa1 || n - at < 2) {
      return false;
    }
    count = le16(p + at);
    at += 2;
    if (count > 16 || count > (n - at) / 16) {
      return false;
    }
    at += count * 16;
  }
  if (at < n) {
    // Optional group-management suite follows the PMKID count/list.
    if (n - at != 4 || !r.mfpc) {
      return false;
    }
    at += 4;
  }
  if (at != n) {
    return false;
  }
  r.valid = true;
  *out = r;
  return true;
}

bool wifi_rsn_parse(const uint8_t *p, size_t n, WifiRsn *out) {
  return security_ie_parse(p, n, false, out);
}

void wifi_prepare(WifiSession *connection, const WifiConfig *config) {
  if (connection) {
    memset(connection, 0, sizeof(*connection));
    connection->config = config;
  }
}

void wifi_observe_scan(void *ctx, const uint8_t *p, size_t n) {
  WifiSession *connection = ctx;
  if (!connection || !connection->config || !p || n < 2 ||
      n > RADIO_PACKET_MAX) {
    return;
  }
  uint16_t event = le16(p);
  p += 2;
  n -= 2;
  if (event == 0x1001 && n == 16 && !(p[0] & 1) && nonzero(p, 6)) {
    memcpy(connection->mac, p, 6);
    connection->result.mac_seen = true;
    // Exact READY identity observed in M2-003 through M2-006. Other
    // protocol versions must stop before the unproven connect commands.
    connection->result.profile_known = p[6] == 2 && le32(p + 8) == 0x230000eb &&
                                       le16(p + 12) == 2 && le16(p + 14) == 3;
    return;
  }
  if (event != 0x1004 || n < 28 || !connection->config->ssid_length ||
      connection->config->ssid_length > 32) {
    return;
  }
  const uint8_t *ssid = NULL, *rsn = NULL, *rsnxe = NULL, *wpa = NULL;
  size_t ssid_n = 0, rsn_n = 0, rsnxe_n = 0, wpa_n = 0;
  for (size_t at = 28; at < n;) {
    if (n - at < 2) {
      return;
    }
    unsigned id = p[at++], len = p[at++];
    if (len > n - at) {
      return;
    }
    if (id == 0) {
      if (ssid || len > 32) {
        return;
      }
      ssid = p + at;
      ssid_n = len;
    }
    if (id == 48) {
      if (rsn) {
        return;
      }
      rsn = p + at;
      rsn_n = len;
    }
    if (id == 221 && len >= 4 &&
        !memcmp(p + at, (const uint8_t[]){0, 0x50, 0xf2, 1}, 4)) {
      if (wpa) {
        return;
      }
      wpa = p + at;
      wpa_n = len;
    }
    if (id == 244) {
      if (rsnxe || len < 1 || len > 16 || (p[at] & 15) + 1u != len) {
        return;
      }
      rsnxe = p + at;
      rsnxe_n = len;
    }
    at += len;
  }
  if (!ssid || ssid_n != connection->config->ssid_length ||
      memcmp(ssid, connection->config->ssid, ssid_n)) {
    return;
  }
  ++connection->result.bss_matches;
  WifiSecurity security = connection->config->security;
  bool wep = security == WIFI_SECURITY_WEP;
  bool open = security == WIFI_SECURITY_OPEN;
  bool protected_ie = !wep && !open;
  bool wpa1 = wifi_security_wpa1(security);
  const uint8_t *selected_ie = wpa1 ? wpa : rsn;
  size_t selected_size = wpa1 ? wpa_n : rsn_n;
  WifiRsn parsed = {0};
  if ((unsigned)security >= WIFI_SECURITY_COUNT ||
      (!!(le16(p + 26) & 16) == open) ||
      (!protected_ie ? (rsn || wpa) : !selected_ie)) {
    ++connection->result.unsupported_security;
    return;
  }
  if (protected_ie && !security_ie_parse(selected_ie + (wpa1 ? 4 : 0),
                                         selected_size - (wpa1 ? 4 : 0),
                                         wpa1,
                                         &parsed)) {
    ++connection->result.malformed_rsn;
    return;
  }
  bool cipher_matches = wifi_security_tkip(security)
                            ? parsed.tkip_group && parsed.tkip_pairwise
                            : parsed.ccmp_group && parsed.ccmp_pairwise;
  if ((protected_ie && (!cipher_matches || !parsed.psk || parsed.mfpr)) ||
      !frequency(le16(p)) || (p[6] & 1) || !nonzero(p + 6, 6)) {
    ++connection->result.unsupported_security;
    return;
  }
  ++connection->result.eligible_events;
  int16_t rssi = (int16_t)le16(p + 4);
  if (!connection->result.selected || rssi > connection->result.selected_rssi) {
    memcpy(connection->bssid, p + 6, 6);
    connection->result.selected = true;
    connection->result.security_compatible = true;
    connection->result.selected_frequency = le16(p);
    connection->result.selected_rssi = rssi;
    connection->result.rsn_capabilities = parsed.capabilities;
    connection->ap_rsn_bytes = 0;
    if (protected_ie) {
      connection->ap_rsn[0] = wpa1 ? 221 : 48;
      connection->ap_rsn[1] = (uint8_t)selected_size;
      memcpy(connection->ap_rsn + 2, selected_ie, selected_size);
      connection->ap_rsn_bytes = (uint16_t)(selected_size + 2);
    }
    connection->ap_rsnxe_bytes = 0;
    if (protected_ie && !wpa1 && rsnxe) {
      connection->ap_rsnxe[0] = 244;
      connection->ap_rsnxe[1] = (uint8_t)rsnxe_n;
      memcpy(connection->ap_rsnxe + 2, rsnxe, rsnxe_n);
      connection->ap_rsnxe_bytes = (uint16_t)(rsnxe_n + 2);
    }
  }
}

static uint32_t add_counter(uint32_t total, uint32_t delta) {
  return delta > UINT32_MAX - total ? UINT32_MAX : total + delta;
}

static void decode_target_stats(WifiSession *connection,
                                const uint8_t *packet,
                                size_t bytes) {
  WifiTargetStats *stats = &connection->result.target_stats;
  if (!stats->pending && !stats->overdue) {
    return;  // Unsolicited/duplicate reports cannot inflate the totals.
  }
  // One reply is still owed to a request that timed out; see the sampler.
  bool late = !stats->pending;
  stats->pending = false;
  stats->overdue = false;
  stats->last_report_bytes = (uint16_t)bytes;
  // NWM uses the 0xd5-byte AR6k layout, possibly padded to a word boundary.
  // Its dispatcher rounds the length to 0xd8; the consumer's final field is
  // at 0xd4. Do not interpret the incompatible 0xa9/0xed-byte Linux variants.
  // Verified offsets and source fingerprints: docs/WEP-NATIVE-ORDER.md.
  if (!connection->result.profile_known || bytes < 0xd5 || bytes > 0xd8) {
    ++stats->invalid_reports;
    stats->disabled = true;
    return;
  }
  stats->tx_packets = add_counter(stats->tx_packets, le32(packet + 0x0c));
  stats->tx_failed = add_counter(stats->tx_failed, le32(packet + 0x54));
  stats->tx_retries = add_counter(stats->tx_retries, le32(packet + 0x58));
  stats->rx_packets = add_counter(stats->rx_packets, le32(packet + 0x64));
  stats->rx_errors = add_counter(stats->rx_errors, le32(packet + 0x88));
  stats->rx_crc_errors = add_counter(stats->rx_crc_errors, le32(packet + 0x8c));
  stats->rx_key_misses = add_counter(stats->rx_key_misses, le32(packet + 0x90));
  stats->rx_decrypt_errors =
      add_counter(stats->rx_decrypt_errors, le32(packet + 0x94));
  stats->last_report_ms = connection->clock_ms;
  // Signed, little-endian average beacon RSSI in the native 0xd5-byte layout.
  // Zero/invalid readings remain unavailable, rather than implying full bars.
  uint16_t raw_signal = le16(packet + 0xcc);
  int signal = raw_signal < 0x8000 ? raw_signal : (int)raw_signal - 0x10000;
  stats->beacon_rssi = (int16_t)signal;
  if (connection->result.associated && signal >= -127 && signal < 0) {
    connection->result.signal_dbm = (int16_t)signal;
    connection->result.signal_ms = connection->clock_ms;
    connection->result.signal_valid = true;
  }
  ++stats->reports;
  stats->misses = 0;
  if (late) {
    // The target does answer: return to the normal interval from here.
    ++stats->late_reports;
    connection->stats_next_ms = connection->clock_ms + wifi_stats_retry_ms(0);
  }
}

WifiSessionError wifi_decode_event(WifiSession *connection,
                                   const uint8_t *p,
                                   size_t n) {
  if (!connection || !p || n < 2 || n > RADIO_PACKET_MAX - 6) {
    return WIFI_EVENT_FORMAT;
  }
  WifiSessionResult *connection_result = &connection->result;
  uint16_t event = le16(p);
  p += 2;
  n -= 2;
  ++connection_result->control_frames;
  connection_result->last_event = event;
  connection_result->last_event_bytes = (uint16_t)n;
  if (event == 0x100b) {
    decode_target_stats(connection, p, n);
    return WIFI_OK;
  }
  if (event == 0x1005) {
    WifiTargetStats *stats = &connection_result->target_stats;
    if (n >= 3 && le16(p) == 0x10 && stats->enabled && stats->requests) {
      ++stats->command_errors;
      stats->command_error = p[2];
      stats->pending = false;
      stats->overdue = false;
      stats->disabled = true;
      return WIFI_OK;  // Optional telemetry must not take down networking.
    }
    connection_result->command_error_valid = n >= 3;
    connection_result->command_error_id = n >= 3 ? le16(p) : 0;
    connection_result->command_error_code = n >= 3 ? p[2] : 0;
    return WIFI_WMI_ERROR;
  }
  if (event == 0x1009) {
    // WMI_TKIP_MICERR_EVENT: key index, multicast flag. Report through the
    // upstream supplicant and stop traffic; recovery imposes a 60-second hold.
    if (n != 2 || p[0] > 3 || p[1] > 1 || !connection->config ||
        !wifi_security_tkip(connection->config->security) ||
        !connection_result->associated) {
      return WIFI_EVENT_FORMAT;
    }
    connection->tkip_mic_failure = true;
    wifi_auth_mic_failure(connection->auth, !p[1]);
    return WIFI_OK;
  }
  if (event == 0x100d) {
    return WIFI_WMI_ERROR;
  }
  if (event == 0x1002) {
    connection_result->assoc_bytes = (uint16_t)n;
    if (n < 19 || connection_result->stage != WIFI_ASSOC_WAIT ||
        connection_result->associated) {
      return WIFI_EVENT_FORMAT;
    }
    connection_result->beacon_ie_bytes = p[16];
    connection_result->assoc_request_bytes = p[17];
    connection_result->assoc_response_bytes = p[18];
    size_t tail = (size_t)p[16] + p[17] + p[18];
    // Pinned packed WMI_CONNECT_EVENT has 19 fixed bytes plus assocInfo[1].
    // Only declared bytes are consumed; allow the one-byte array placeholder.
    if (tail > n - 19 || n - 19 - tail > 1 || (p[17] && p[17] < 4) ||
        (p[18] && p[18] < 6)) {
      return WIFI_EVENT_FORMAT;
    }
    if (le16(p) != connection_result->selected_frequency ||
        memcmp(p + 2, connection->bssid, 6) || le32(p + 12) != 1) {
      return WIFI_ASSOC_MISMATCH;
    }
    connection_result->associated = true;
    return WIFI_OK;
  }
  if (event == 0x1003) {
    connection_result->disconnect_bytes = (uint16_t)n;
    connection_result->disconnect_valid = false;
    connection_result->disconnect_status = 0;
    connection_result->disconnect_reason = 0;
    connection_result->disconnect_full = n >= 10;
    connection_result->disconnect_assoc_bytes = 0;
    connection_result->disconnect_tail_bytes = 0;
    if (n >= 10) {
      connection_result->disconnect_assoc_bytes = p[9];
      connection_result->disconnect_tail_bytes = (uint16_t)(n - 10);
      // Pinned WMI_DISCONNECT_EVENT has 10 fixed bytes + assocInfo[1].
      // As for CONNECT, bound the declared tail and permit at most that
      // one array placeholder; never consume or log its contents.
      // M3-008 recorded n=11 but not p[9]; length metadata above lets
      // the next physical run confirm or reject this explanation.
      if ((size_t)p[9] > n - 10 || n - 10 - p[9] > 1) {
        return WIFI_EVENT_FORMAT;
      }
      connection_result->disconnect_status = le16(p);
      connection_result->disconnect_reason = p[8];
    } else if (n == 7 || n == 9) {
      connection_result->disconnect_status = 0;
      connection_result->disconnect_reason = p[6];
    } else {
      return WIFI_EVENT_FORMAT;
    }
    connection_result->disconnect_valid = true;
    return WIFI_DISCONNECTED;
  }
  // Informational events never imply association or authentication.
  return WIFI_OK;
}

// Authentication and rekey RX are allowed only while their owners are live.
// Explicit cases keep future/terminal enum values from inheriting permission.
static bool accepts_eapol(WifiSessionStage stage, bool ip_enabled) {
  switch (stage) {
    case WIFI_EAPOL_WAIT:
    case WIFI_AUTH_TX:
    case WIFI_AUTH_WAIT:
      return true;
    case WIFI_M4_TX:
    case WIFI_KEY_INSTALL:
    case WIFI_DHCP_WAIT:
    case WIFI_DHCP_BOUND:
    case TCP_DIAG_WAIT:
    case TCP_DIAG_RUN:
    case WIFI_GROUP_UPDATE:
    case FTP_SERVING:
    case WIFI_STATIC_IP_WAIT:
    case WIFI_STATIC_IP_READY:
      return ip_enabled;
    default:
      return false;
  }
}

WifiSessionError wifi_decode_data(WifiSession *connection,
                                  uint8_t ep,
                                  const uint8_t *p,
                                  size_t n) {
  if (!connection) {
    return WIFI_DATA_FORMAT;
  }
  WifiSessionResult *connection_result = &connection->result;
  memset(&connection_result->frame, 0, sizeof(connection_result->frame));
  connection_result->frame.check = NET_FRAME_ARGUMENT;
  if (!connection->link || !p || !ep || ep >= RADIO_ENDPOINTS ||
      !(connection->link->data_endpoints & (1u << ep))) {
    return WIFI_DATA_FORMAT;
  }
  ++connection_result->data_frames;
  connection_result->data_endpoint = ep;
  connection_result->data_bytes = (uint16_t)n;
  connection_result->data_info = n >= 2 ? p[1] : 0;
  connection_result->ethertype = 0;
  NetFrameCheck check = net_nwm_frame(p, n, &connection_result->frame);
  if (check == NET_FRAME_SNAP) {
    // Unsupported protocol is a counted per-packet discard. It cannot
    // reach authentication/lwIP, set readiness or reset any deadline.
    ++connection_result->ignored_data;
    if (connection_result->frame.llc_snap) {
      ++connection_result->unsupported_oui;
    } else {
      ++connection_result->unsupported_llc;
    }
    connection_result->ignored_frame = connection_result->frame;
    return WIFI_OK;
  }
  if (check) {
    return WIFI_DATA_FORMAT;
  }
  // Pinned Calico Ar6kWmiDataHdr: signed RSSI in byte 0, flags in byte 1.
  // Only validated frames affect the display; missing/zero readings are not
  // maximum strength. This telemetry never changes security or link policy.
  int signal_dbm = p[0] < 128 ? p[0] : (int)p[0] - 256;
  if (connection_result->associated && signal_dbm >= -127 && signal_dbm < 0) {
    connection_result->signal_dbm = (int16_t)signal_dbm;
    connection_result->signal_ms = connection->clock_ms;
    connection_result->signal_valid = true;
  }
  // Shared framing removes only validated minimum Ethernet padding.
  const uint8_t *eth = p + 2;
  size_t ethernet_n = 14u + connection_result->frame.declared;
  connection_result->ethertype = connection_result->frame.ethertype;
  if (connection_result->frame.padding) {
    ++connection_result->padded_frames;
    connection_result->padding_bytes += connection_result->frame.padding;
    if (connection_result->ethertype == 0x806) {
      ++connection_result->padded_arp_frames;
    }
    if (connection_result->ethertype == 0x800) {
      ++connection_result->padded_ip_frames;
    }
  }
  if (connection_result->ethertype != 0x888e) {
    if (connection->ip_enabled && net_ip_result()->started &&
        !net_ip_result()->stopped && connection->auth &&
        (connection->auth->result.key_mask == 3 ||
         (connection->config->security == WIFI_SECURITY_OPEN &&
          connection_result->associated)) &&
        !connection->tkip_mic_failure &&
        (connection_result->ethertype == 0x800 ||
         connection_result->ethertype == 0x806)) {
      uint8_t frame[NET_ETH_MAX];
      size_t bytes = sizeof(frame);
      if (!net_nwm_to_eth(p, n, frame, &bytes)) {
        return WIFI_DATA_FORMAT;
      }
      net_ip_input(frame, bytes);
      memset(frame, 0, sizeof(frame));
    } else {
      ++connection_result->ignored_data;
    }
    return WIFI_OK;
  }
  if (connection->config->security == WIFI_SECURITY_WEP ||
      connection->config->security == WIFI_SECURITY_OPEN) {
    ++connection_result->ignored_data;
    return WIFI_OK;  // WEP/Open never start a WPA/EAPOL exchange.
  }
  ++connection_result->eapol_frames;
  if (!connection_result->associated ||
      !accepts_eapol(connection_result->stage, connection->ip_enabled) ||
      memcmp(eth, connection->mac, 6) ||
      memcmp(eth + 6, connection->bssid, 6)) {
    return WIFI_EAPOL_FORMAT;
  }
  const uint8_t *e = eth + 22;
  size_t size = ethernet_n - 22;
  // These are diagnostic fields, not a second EAPOL parser. Upstream owns
  // packet validation; irrelevant/malformed EAPOL must not tear down service.
  connection_result->eapol_version = size ? e[0] : 0;
  connection_result->descriptor = 0;
  connection_result->key_info = 0;
  connection_result->key_length = 0;
  connection_result->key_data_bytes = 0;
  if (size >= 99 && size <= WIFI_AUTH_PACKET_MAX && e[1] == 3) {
    connection_result->descriptor = e[4];
    connection_result->key_info = be16(e + 5);
    connection_result->key_length = be16(e + 7);
    connection_result->key_data_bytes = be16(e + 97);
  }
  if (connection->auth) {
    WifiAuthError error = wifi_auth_receive(
        connection->auth, e, size, connection->mac, connection->bssid);
    connection_result->eapol_m1 = connection->auth->result.m1_seen;
    return error ? WIFI_AUTH_FAILED : WIFI_OK;
  }
  // The historical M1-only probe has no supplicant and retains strict input
  // validation. Native authenticated sessions return through the path above.
  if (size < 99 || size > WIFI_AUTH_PACKET_MAX || e[0] < 1 || e[0] > 3 ||
      e[1] != 3 || be16(e + 2) != size - 4 || e[4] != 2 ||
      connection_result->key_info != 0x008a ||
      connection_result->key_length != 16 ||
      connection_result->key_data_bytes != size - 99 || !nonzero(e + 17, 32) ||
      nonzero(e + 81, 16)) {
    return WIFI_EAPOL_FORMAT;
  }
  // Message-1 key data may contain PMKID KDEs. Validate bounds only; no PMK
  // exists in this probe and no unauthenticated KDE is acted upon.
  for (size_t at = 99; at < size;) {
    if (size - at < 2 || e[at + 1] > size - at - 2) {
      return WIFI_EAPOL_FORMAT;
    }
    at += 2u + e[at + 1];
  }
  connection_result->eapol_m1 = true;
  return WIFI_OK;
}
