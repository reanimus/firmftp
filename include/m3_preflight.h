/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "m2_radio.h"
#include "m3_auth.h"
#include "m3_ip.h"
#include "m3_tcp.h"
#include "ftp.h"

/* Bounded connection attempts and persistent FTP, or finite TCP/auth diagnostics.
 * Historical M1/MIC-only paths remain exercised by host fixtures.
 * One ARM11 application owner; fixed storage; borrowed RX body valid only until
 * next receive. See M3-NETWORK.md for the selected, still-unproven wire profile. */
typedef enum {
    M3_OK, M3_ARGUMENT, M3_NO_WPA2_AES_AP, M3_BAD_RSN, M3_MAC_MISSING,
    M3_CANCELLED, M3_DEADLINE, M3_TRANSPORT, M3_CREDIT_TIMEOUT, M3_WMI_ERROR,
    M3_EVENT_FORMAT, M3_ASSOC_TIMEOUT, M3_DISCONNECTED, M3_ASSOC_MISMATCH,
    M3_DATA_FORMAT, M3_EAPOL_FORMAT, M3_EAPOL_TIMEOUT, M3_UNSUPPORTED_PROFILE,
    M3_AUTH_FAILED, M3_AUTH_TIMEOUT, M3_IP_INIT, M3_DHCP_TIMEOUT, M3_IP_LOST, M3_IP_RESOURCE,
    M3_TCP_INIT_ERROR, M3_TCP_FAILED, M3_GROUP_TIMEOUT, M3_UNEXPECTED_AUTH
} M3Error;
typedef enum {
    M3_SELECT, M3_CONFIGURE, M3_ASSOC_WAIT, M3_EAPOL_WAIT,
    M3_EAPOL_OBSERVED, M3_DISCONNECT, M3_AUTH_TX, M3_AUTH_WAIT, M3_AUTH_VERIFIED,
    M3_M4_TX, M3_KEY_INSTALL, M3_DHCP_WAIT, M3_DHCP_BOUND,
    M3_TCP_WAIT, M3_TCP_RUN, M3_TCP_DONE, M3_GROUP_UPDATE, FTP_SERVING, M3_STAGE_COUNT
} M3Stage;
typedef struct {
    bool valid, ccmp_group, ccmp_pairwise, psk, mfpc, mfpr;
    uint16_t capabilities;
} M3Rsn;
typedef struct {
    M3Error error;
    M3Stage stage;
    uint32_t elapsed_ticks, stage_ticks[M3_STAGE_COUNT];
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
    M2Error transport_error;
    uint32_t sync_submitted,keys_submitted;
    uint32_t group_updates,group_last_ticks,group_max_ticks;
    M3FrameInfo frame,ignored_frame;
    uint32_t unsupported_llc,unsupported_oui;
    uint32_t padded_frames,padding_bytes,padded_arp_frames,padded_ip_frames;
    bool bad_pmk_substituted;
} M3Result;
typedef struct {
    void *ctx;
    M2Error (*command)(void *,uint16_t,const uint8_t *,size_t);
    M2Error (*receive)(void *,uint32_t,uint8_t *,const uint8_t **,size_t *);
    uint32_t (*ticks)(void *);
    bool (*cancel)(void *);
    uint32_t ticks_per_ms;
    uint8_t control_endpoint, data_endpoints; /* Bitmask from connected services. */
    M2Error (*transmit)(void *,uint8_t,const uint8_t *,size_t);
    uint8_t tx_endpoint; /* Assigned to WMI_DATA_BE service 0101. */
} M3Link;
typedef struct {
    M3Result result;
    const M2Config *config;
    const M3Link *link;
    void (*notify)(M3Stage);
    uint32_t started,last_tick,clock_ms,tick_remainder;
    M3Auth *auth; /* Optional fixed, private handshake workspace; owner retains it. */
    /* Private identities are for matching only; never print or log. */
    uint8_t mac[6], bssid[6];
    uint8_t ap_rsn[257],ap_rsnxe[18];
    uint16_t ap_rsn_bytes,ap_rsnxe_bytes;
    bool dhcp_probe; /* Native M3-003 requires full keys+DHCP; old host fixtures may omit it. */
    bool tcp_probe; /* M3-006 finite ten-minute diagnostic; host DHCP fixtures may omit. */
    const FtpConfig *ftp_config;
    const FtpIo *ftp_storage;
    uint32_t ip_seed;
    bool group_servicing;
    uint32_t group_started;
    bool auth_rejection_probe; /* Real auth exchange with incorrect RAM key, never IP. */
} M3Probe;

bool m3_rsn_parse(const uint8_t *,size_t,M3Rsn *);
void m3_prepare(M3Probe *,const M2Config *);
void m3_observe_scan(void *,const uint8_t *,size_t);
M3Error m3_decode_event(M3Probe *,const uint8_t *,size_t);
M3Error m3_decode_data(M3Probe *,uint8_t,const uint8_t *,size_t);
M3Error m3_preflight(M3Probe *,const M3Link *,void (*)(M3Stage));
const char *m3_error_name(M3Error);
const char *m3_stage_name(M3Stage);
/* Caller must first durably reserve a fresh nonce, as for a normal handshake.
 * Changes only the auth context; original PMK/nonce inputs are borrowed/unchanged. */
bool m3_bad_pmk_init(M3Probe *,const uint8_t pmk[32],const uint8_t nonce[32]);
bool m3_bad_pmk_rejected(const M3Probe *);
/* Dedicated passive-scan negative test. Output is a distinct RAM-only SSID;
 * caller retains both configs. No entropy or auth input is needed. The ordinary
 * scan observer watches the original config only as evidence radio RX works.
 * Never continue to association, even if the test SSID unexpectedly appears. */
bool m3_absent_config(M2Config *out,const M2Config *configured);
bool m3_absent_rejected(const M2Result *scan,const M3Probe *configured_witness);
