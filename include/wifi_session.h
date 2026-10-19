/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "radio.h"
#include "wifi_auth.h"
#include "net_ip.h"
#include "tcp_diag.h"
#include "ftp.h"

/* Bounded connection attempts and persistent FTP, or finite TCP/auth diagnostics.
 * Historical M1/MIC-only paths remain exercised by host fixtures.
 * One ARM11 application owner; fixed storage; borrowed RX body valid only until
 * next receive. See M3-NETWORK.md for the wire profile and original hardware experiments. */
typedef enum {
    WIFI_OK, WIFI_ARGUMENT, WIFI_NO_WPA2_AES_AP, WIFI_BAD_RSN, WIFI_MAC_MISSING,
    WIFI_CANCELLED, WIFI_DEADLINE, WIFI_TRANSPORT, WIFI_CREDIT_TIMEOUT, WIFI_WMI_ERROR,
    WIFI_EVENT_FORMAT, WIFI_ASSOC_TIMEOUT, WIFI_DISCONNECTED, WIFI_ASSOC_MISMATCH,
    WIFI_DATA_FORMAT, WIFI_EAPOL_FORMAT, WIFI_EAPOL_TIMEOUT, WIFI_UNSUPPORTED_PROFILE,
    WIFI_AUTH_FAILED, WIFI_AUTH_TIMEOUT, NET_IP_INIT, WIFI_DHCP_TIMEOUT, NET_IP_LOST, NET_IP_RESOURCE,
    TCP_DIAG_INIT_ERROR, TCP_DIAG_FAILED, WIFI_GROUP_TIMEOUT, WIFI_UNEXPECTED_AUTH
} WifiSessionError;
typedef enum {
    WIFI_SELECT, WIFI_CONFIGURE, WIFI_ASSOC_WAIT, WIFI_EAPOL_WAIT,
    WIFI_EAPOL_OBSERVED, WIFI_DISCONNECT, WIFI_AUTH_TX, WIFI_AUTH_WAIT, WIFI_AUTH_VERIFIED,
    WIFI_M4_TX, WIFI_KEY_INSTALL, WIFI_DHCP_WAIT, WIFI_DHCP_BOUND,
    TCP_DIAG_WAIT, TCP_DIAG_RUN, TCP_DIAG_DONE, WIFI_GROUP_UPDATE, FTP_SERVING, WIFI_STAGE_COUNT
} WifiSessionStage;
typedef struct {
    bool valid, ccmp_group, ccmp_pairwise, psk, mfpc, mfpr;
    uint16_t capabilities;
} WifiRsn;
typedef struct {
    WifiSessionError error;
    WifiSessionStage stage;
    uint32_t elapsed_ticks, stage_ticks[WIFI_STAGE_COUNT];
    uint32_t bss_matches, eligible_events, malformed_rsn, unsupported_security;
    uint32_t control_frames, data_frames, ignored_data, eapol_frames;
    uint32_t data_tx_frames, data_tx_bytes;
    uint32_t rx_polls,rx_poll_ticks,rx_poll_max_ticks,rx_poll_timeouts;
    uint16_t selected_frequency, rsn_capabilities;
    int16_t selected_rssi;
    uint16_t last_command, last_command_bytes, last_event, last_event_bytes;
    uint16_t command_error_id, disconnect_status, disconnect_bytes;
    uint8_t command_error_code, disconnect_reason;
    uint16_t disconnect_tail_bytes;
    uint8_t disconnect_assoc_bytes;
    bool disconnect_full;
    uint8_t data_endpoint, data_info, eapol_version, descriptor;
    uint16_t data_bytes, ethertype, key_info, key_length, key_data_bytes;
    uint16_t assoc_bytes;
    uint8_t beacon_ie_bytes, assoc_request_bytes, assoc_response_bytes;
    bool mac_seen, profile_known, selected, associated, eapol_m1, disconnect_submitted;
    bool command_error_valid, disconnect_valid, security_compatible;
    RadioError transport_error;
    uint32_t sync_submitted,keys_submitted;
    uint32_t group_updates,group_last_ticks,group_max_ticks;
    NetFrameInfo frame,ignored_frame;
    uint32_t unsupported_llc,unsupported_oui;
    uint32_t padded_frames,padding_bytes,padded_arp_frames,padded_ip_frames;
    bool bad_pmk_substituted;
} WifiSessionResult;
typedef struct {
    void *ctx;
    RadioError (*command)(void *,uint16_t,const uint8_t *,size_t);
    RadioError (*receive)(void *,uint32_t,uint8_t *,const uint8_t **,size_t *);
    uint32_t (*ticks)(void *);
    bool (*cancel)(void *);
    uint32_t ticks_per_ms;
    uint8_t control_endpoint, data_endpoints; /* Bitmask from connected services. */
    RadioError (*transmit)(void *,uint8_t,const uint8_t *,size_t);
    uint8_t tx_endpoint; /* Assigned to WMI_DATA_BE service 0101. */
} WifiLink;
typedef struct {
    WifiSessionResult result;
    const WifiConfig *config;
    const WifiLink *link;
    void (*notify)(WifiSessionStage);
    uint32_t started,last_tick,clock_ms,tick_remainder;
    WifiAuth *auth; /* Optional fixed, private handshake workspace; owner retains it. */
    /* Private identities are for matching only; never print or log. */
    uint8_t mac[6], bssid[6];
    uint8_t ap_rsn[257],ap_rsnxe[18];
    uint16_t ap_rsn_bytes,ap_rsnxe_bytes;
    bool dhcp_probe; /* Native serving requires full keys+DHCP; old host fixtures may omit it. */
    bool tcp_probe; /* Finite ten-minute memory diagnostic; host DHCP fixtures may omit. */
    const FtpConfig *ftp_config;
    const FtpIo *ftp_storage;
    uint32_t ip_seed;
    bool group_servicing;
    uint32_t group_started;
    bool auth_rejection_probe; /* Real auth exchange with incorrect RAM key, never IP. */
} WifiSession;

bool wifi_rsn_parse(const uint8_t *,size_t,WifiRsn *);
void wifi_prepare(WifiSession *,const WifiConfig *);
void wifi_observe_scan(void *,const uint8_t *,size_t);
WifiSessionError wifi_decode_event(WifiSession *,const uint8_t *,size_t);
WifiSessionError wifi_decode_data(WifiSession *,uint8_t,const uint8_t *,size_t);
WifiSessionError wifi_session_run(WifiSession *,const WifiLink *,void (*)(WifiSessionStage));
const char *wifi_error_name(WifiSessionError);
const char *wifi_stage_name(WifiSessionStage);
/* Caller must first durably reserve a fresh nonce, as for a normal handshake.
 * Changes only the auth context; original PMK/nonce inputs are borrowed/unchanged. */
bool wifi_bad_pmk_init(WifiSession *,const uint8_t pmk[32],const uint8_t nonce[32]);
bool wifi_bad_pmk_rejected(const WifiSession *);
/* Dedicated passive-scan negative test. Output is a distinct RAM-only SSID;
 * caller retains both configs. No entropy or auth input is needed. The ordinary
 * scan observer watches the original config only as evidence radio RX works.
 * Never continue to association, even if the test SSID unexpectedly appears. */
bool wifi_absent_config(WifiConfig *out,const WifiConfig *configured);
bool wifi_absent_rejected(const RadioResult *scan,const WifiSession *configured_witness);
