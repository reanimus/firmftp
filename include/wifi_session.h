/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "radio.h"
#include "wifi_auth.h"
#include "net_ip.h"
#include "tcp_diag.h"
#include "ftp.h"

// Bounded connection attempts and persistent FTP, or finite TCP/auth
// diagnostics. Historical M1/MIC-only paths remain exercised by host fixtures.
// One ARM11 application owner; fixed storage; borrowed RX body valid only until
// next receive. See M3-NETWORK.md for the wire profile and original hardware
// experiments.
typedef enum {
  WIFI_OK,
  WIFI_ARGUMENT,
  WIFI_NO_WPA2_AES_AP,
  WIFI_BAD_RSN,
  WIFI_MAC_MISSING,
  WIFI_CANCELLED,
  WIFI_DEADLINE,
  WIFI_TRANSPORT,
  WIFI_CREDIT_TIMEOUT,
  WIFI_WMI_ERROR,
  WIFI_EVENT_FORMAT,
  WIFI_ASSOC_TIMEOUT,
  WIFI_DISCONNECTED,
  WIFI_ASSOC_MISMATCH,
  WIFI_DATA_FORMAT,
  WIFI_EAPOL_FORMAT,
  WIFI_EAPOL_TIMEOUT,
  WIFI_UNSUPPORTED_PROFILE,
  WIFI_AUTH_FAILED,
  WIFI_AUTH_TIMEOUT,
  NET_IP_INIT,
  WIFI_DHCP_TIMEOUT,
  NET_IP_LOST,
  NET_IP_RESOURCE,
  TCP_DIAG_INIT_ERROR,
  TCP_DIAG_FAILED,
  WIFI_GROUP_TIMEOUT,
  WIFI_UNEXPECTED_AUTH,
  NET_IP_CONFLICT,
  NET_IP_TIMEOUT,
  WIFI_TKIP_MIC_FAILURE
} WifiSessionError;

typedef enum {
  WIFI_SELECT,
  WIFI_CONFIGURE,
  WIFI_ASSOC_WAIT,
  WIFI_EAPOL_WAIT,
  WIFI_EAPOL_OBSERVED,
  WIFI_DISCONNECT,
  WIFI_AUTH_TX,
  WIFI_AUTH_WAIT,
  WIFI_AUTH_VERIFIED,
  WIFI_M4_TX,
  WIFI_KEY_INSTALL,
  WIFI_DHCP_WAIT,
  WIFI_DHCP_BOUND,
  TCP_DIAG_WAIT,
  TCP_DIAG_RUN,
  TCP_DIAG_DONE,
  WIFI_GROUP_UPDATE,
  FTP_SERVING,
  WIFI_STATIC_IP_WAIT,
  WIFI_STATIC_IP_READY,
  WIFI_STAGE_COUNT
} WifiSessionStage;

typedef struct {
  bool valid;
  bool ccmp_group;
  bool ccmp_pairwise;
  bool tkip_group;
  bool tkip_pairwise;
  bool psk;
  bool mfpc;
  bool mfpr;
  uint16_t capabilities;
} WifiRsn;

typedef struct {
  // NWM statistics are interval deltas. Accumulate with saturation per
  // connection attempt; these are target counters, not host delivery proofs.
  uint32_t tx_packets, tx_failed, tx_retries;
  uint32_t rx_packets, rx_errors, rx_crc_errors, rx_key_misses,
      rx_decrypt_errors;
  uint32_t requests, reports, timeouts, send_failures, invalid_reports;
  uint32_t command_errors, last_report_ms;
  uint16_t last_report_bytes;
  uint8_t command_error;
  bool enabled, pending, disabled;
} WifiTargetStats;

typedef struct {
  WifiSessionError error;
  WifiSessionStage stage;
  uint32_t elapsed_ticks;
  uint32_t stage_ticks[WIFI_STAGE_COUNT];
  uint32_t bss_matches;
  uint32_t eligible_events;
  uint32_t malformed_rsn;
  uint32_t unsupported_security;
  uint32_t control_frames;
  uint32_t data_frames;
  uint32_t ignored_data;
  uint32_t eapol_frames;
  uint32_t data_tx_frames;
  uint32_t data_tx_bytes;
  uint32_t rx_polls;
  uint32_t rx_poll_ticks;
  uint32_t rx_poll_max_ticks;
  uint32_t rx_poll_timeouts;
  uint16_t selected_frequency;
  uint16_t rsn_capabilities;
  int16_t selected_rssi;
  uint16_t last_command;
  uint16_t last_command_bytes;
  uint16_t last_event;
  uint16_t last_event_bytes;
  uint16_t command_error_id;
  uint16_t disconnect_status;
  uint16_t disconnect_bytes;
  uint8_t command_error_code;
  uint8_t disconnect_reason;
  uint16_t disconnect_tail_bytes;
  uint8_t disconnect_assoc_bytes;
  bool disconnect_full;
  uint8_t data_endpoint;
  uint8_t data_info;
  uint8_t eapol_version;
  uint8_t descriptor;
  uint16_t data_bytes;
  uint16_t ethertype;
  uint16_t key_info;
  uint16_t key_length;
  uint16_t key_data_bytes;
  uint16_t assoc_bytes;
  uint8_t beacon_ie_bytes;
  uint8_t assoc_request_bytes;
  uint8_t assoc_response_bytes;
  bool mac_seen;
  bool profile_known;
  bool selected;
  bool associated;
  bool eapol_m1;
  bool disconnect_submitted;
  bool command_error_valid;
  bool disconnect_valid;
  bool security_compatible;
  RadioError transport_error;
  uint32_t sync_submitted;
  uint32_t keys_submitted;
  uint32_t group_updates;
  uint32_t group_last_ticks;
  uint32_t group_max_ticks;
  NetFrameInfo frame, ignored_frame;
  uint32_t unsupported_llc;
  uint32_t unsupported_oui;
  uint32_t padded_frames;
  uint32_t padding_bytes;
  uint32_t padded_arp_frames;
  uint32_t padded_ip_frames;
  bool bad_pmk_substituted;
  WifiTargetStats target_stats;
} WifiSessionResult;

typedef struct {
  void *ctx;
  RadioError (*command)(void *, uint16_t, const uint8_t *, size_t);
  RadioError (*receive)(
      void *, uint32_t, uint8_t *, const uint8_t **, size_t *);
  uint32_t (*ticks)(void *);
  bool (*cancel)(void *);
  uint32_t ticks_per_ms;
  uint8_t control_endpoint,
      data_endpoints; /* Bitmask from connected services. */
  RadioError (*transmit)(void *, uint8_t, const uint8_t *, size_t);
  uint8_t tx_endpoint; /* Assigned to WMI_DATA_BE service 0101. */
} WifiLink;

typedef struct {
  WifiSessionResult result;
  const WifiConfig *config;
  const WifiLink *link;
  void (*notify)(WifiSessionStage);
  uint32_t started;
  uint32_t last_tick;
  uint32_t clock_ms;
  uint32_t tick_remainder;
  WifiAuth *
      auth; /* Optional fixed, private handshake workspace; owner retains it. */
  // Private identities are for matching only; never print or log.
  uint8_t mac[6];
  uint8_t bssid[6];
  uint8_t ap_rsn[257];
  uint8_t ap_rsnxe[18];
  uint16_t ap_rsn_bytes;
  uint16_t ap_rsnxe_bytes;
  bool ip_enabled; /* Native serving requires keys and IP; auth-only fixtures
                       may omit it. */
  NetIpConfig ip_config; /* Copied settings, reapplied on every connection. */
  bool tcp_probe; /* Finite ten-minute memory diagnostic; host DHCP fixtures may
                     omit. */
  const FtpConfig *ftp_config;
  const FtpIo *ftp_storage;
  uint32_t ip_seed;
  bool group_servicing;
  bool tkip_mic_failure;
  uint32_t group_started;
  uint32_t stats_next_ms, stats_deadline_ms;
  bool auth_rejection_probe; /* Real auth exchange with incorrect RAM key, never
                                IP. */
} WifiSession;

bool wifi_rsn_parse(const uint8_t *p, size_t n, WifiRsn *out);
void wifi_prepare(WifiSession *connection, const WifiConfig *config);
void wifi_observe_scan(void *ctx, const uint8_t *p, size_t n);
WifiSessionError wifi_decode_event(WifiSession *connection,
                                   const uint8_t *p,
                                   size_t n);
WifiSessionError wifi_decode_data(WifiSession *connection,
                                  uint8_t ep,
                                  const uint8_t *p,
                                  size_t n);

/**
 * Run association, authentication and IP/service polling in application
 * context. The caller retains the link, configuration, auth workspace and
 * callbacks until return. A serving session has no lifetime cap; individual
 * hardware/protocol waits keep their deadlines and cancellation checks. On
 * return the outer owner decides whether the drained connection can rescan or
 * needs a radio restart.
 */
WifiSessionError wifi_session_run(WifiSession *connection,
                                  const WifiLink *link,
                                  void (*notify)(WifiSessionStage));
const char *wifi_error_name(WifiSessionError e);
const char *wifi_stage_name(WifiSessionStage s);
// Caller must first durably reserve a fresh nonce, as for a normal handshake.
// Changes only the auth context; original PMK/nonce inputs are
// borrowed/unchanged.
bool wifi_bad_pmk_init(WifiSession *connection,
                       const uint8_t pmk[32],
                       const uint8_t nonce[32]);
bool wifi_bad_pmk_rejected(const WifiSession *connection);
// Dedicated passive-scan negative test. Output is a distinct RAM-only SSID;
// caller retains both configs. No entropy or auth input is needed. The ordinary
// scan observer watches the original config only as evidence radio RX works.
// Never continue to association, even if the test SSID unexpectedly appears.
bool wifi_absent_config(WifiConfig *out, const WifiConfig *configured);
bool wifi_absent_rejected(const RadioResult *scan, const WifiSession *known);
