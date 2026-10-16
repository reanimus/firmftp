/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "m1_sdio.h"

/* All calls run synchronously in ARM11 application context. The owner retains
 * the link, immutable firmware and this workspace for the complete call.
 * No interrupts, DMA, allocation, filesystem calls, or raw packet logging.
 * RX/TX storage is reused only after the synchronous SDIO operation returns.
 * See docs/M2-RADIO.md for the pinned wire/register sources and experiments. */
#define M2_PACKET_MAX 2048u
#define M2_ENDPOINTS 8u /* Host table bound; target READY may advertise more. */
#define M2_CHANNELS 32u
#define M2_AP_MAX 32u
#define M2_SESSION_MS 45000u
typedef enum {
    M2_OK, M2_ARGUMENT, M2_UNSUPPORTED, M2_FIRMWARE_SIZE, M2_FIRMWARE_HASH, M2_FIRMWARE_FORMAT,
    M2_CANCELLED, M2_SESSION_TIMEOUT, M2_IO, M2_NOT_COLD,
    M2_BMI_CREDIT_TIMEOUT, M2_BMI_RESPONSE_TIMEOUT, M2_BMI_FORMAT,
    M2_TARGET_RANGE, M2_BOARD_TIMEOUT, M2_BOARD_INVALID,
    M2_HTC_TIMEOUT, M2_HTC_FORMAT, M2_HTC_SERVICE, M2_HTC_CREDITS,
    M2_WMI_TIMEOUT, M2_WMI_FORMAT, M2_WMI_COMMAND_ERROR, M2_TARGET_ERROR,
    M2_CHANNEL_LIST, M2_SCAN_TIMEOUT, M2_SCAN_FAILED, M2_NO_NETWORKS,
    M2_AP_NOT_FOUND, M2_AP_UNCONFIGURED
} M2Error;
typedef enum {
    M2_VALIDATE, M2_COLD_STATE, M2_TARGET_INFO, M2_CLOCKS, M2_HELPER_LOAD,
    M2_HELPER_EXECUTE, M2_MAIN_LOAD, M2_DATASET_LOAD, M2_BMI_HANDOFF,
    M2_BOARD_READY, M2_HTC_READY, M2_HTC_CONNECT, M2_HTC_SETUP,
    M2_WMI_READY, M2_CHANNEL_QUERY, M2_PASSIVE_SCAN, M2_SCAN_COMPLETE,
    M2_STAGE_COUNT
} M2Stage;
/* Failed HTC validation rule, independent of the high-level boot stage.
 * Diagnostic framing/control fields only; never retain packet payloads. */
typedef enum {
    M2_HTC_CHECK_NONE, M2_HTC_CHECK_LOOKAHEAD, M2_HTC_CHECK_LOOKAHEAD_MATCH,
    M2_HTC_CHECK_HEADER, M2_HTC_CHECK_ENDPOINT, M2_HTC_CHECK_TRAILER,
    M2_HTC_CHECK_CREDIT_REPORT, M2_HTC_CHECK_READY_ENDPOINT, M2_HTC_CHECK_READY_LENGTH,
    M2_HTC_CHECK_READY_ID, M2_HTC_CHECK_READY_CREDITS, M2_HTC_CHECK_READY_CREDIT_SIZE,
    M2_HTC_CHECK_READY_ENDPOINTS, M2_HTC_CHECK_SERVICE
} M2HtcCheck;
typedef struct {
    M2HtcCheck check;
    uint32_t lookahead, header;
    uint16_t payload_bytes, control_id, ready_credits, ready_credit_size;
    uint16_t service_id, service_max_message;
    uint8_t control[2], ready_endpoints;
    uint8_t service_status, service_endpoint;
    bool header_valid, control_valid, ready_valid, service_valid;
} M2HtcDiagnostic;
/* Last channel-list reply only; public format metadata, never a raw WMI body.
 * Validity flags mean a field was present, not that the candidate was accepted. */
typedef enum {
    M2_CHANNEL_CHECK_NONE, M2_CHANNEL_CHECK_STATE, M2_CHANNEL_CHECK_HEADER,
    M2_CHANNEL_CHECK_COUNT, M2_CHANNEL_CHECK_LENGTH, M2_CHANNEL_CHECK_FREQUENCY,
    M2_CHANNEL_CHECK_DUPLICATE
} M2ChannelCheck;
typedef struct {
    M2ChannelCheck check;
    uint16_t payload_bytes, expected_bytes, frequency;
    uint8_t reserved, count, entry_index;
    bool header_valid, entry_valid;
} M2ChannelDiagnostic;
typedef struct { const char *name; uint32_t size; uint8_t sha256[32]; } M2BlobSpec;
typedef struct {
    const char *id;
    uint16_t vendor, device;
    uint32_t chip_id, bmi_version, bmi_type, hi, ram_start, ram_end;
    uint32_t helper_load, helper_execute, helper_parameter, main_load, dataset_load;
    M2BlobSpec blobs[4]; /* database, main, helper code, helper data */
} M2Profile;
typedef struct { const uint8_t *data[4]; size_t size[4]; } M2Firmware;
typedef struct {
    bool allow_log_write;
    bool plaintext_credentials; /* M3 wifi_auth=passphrase; otherwise legacy auth file. */
    uint8_t ssid[32], ssid_length; /* Only compared locally; never logged. */
} M2Config;
typedef struct {
    uint8_t bssid[6]; /* Private, retained only to deduplicate this scan. */
    uint16_t frequency;
    int16_t rssi;
    uint8_t security; /* capability privacy bit / RSN IE, not authentication. */
    bool target_match;
} M2Ap;
typedef struct { uint16_t service, max_message, debt; } M2Endpoint;
typedef struct {
    M2Error error;
    M2Stage stage;
    uint32_t elapsed_ticks, stage_ticks[M2_STAGE_COUNT];
    uint32_t bmi_version, bmi_type, bmi_commands, bmi_last_command;
    uint32_t upload_bytes, expanded_bytes, helper_result, board_before, board_after, board_pointer;
    uint32_t wmi_version, scan_status, rx_packets, tx_packets, unknown_events;
    uint16_t wmi_version12, wmi_version14, last_event, last_event_size;
    uint16_t wmi_command_error_id;
    uint8_t wmi_command_error_code;
    uint16_t credit_total, credit_available, credit_size;
    uint32_t credit_returned;
    uint8_t max_endpoints, control_endpoint, verified_blobs, phy;
    uint8_t host_status, cpu_status, error_status, count_status, lookahead_valid;
    uint8_t channel_count, ap_count, target_count;
    uint16_t bss_events, ap_overflow;
    bool htc_ready, wmi_ready, channels_ready, scan_done;
    bool wmi_command_error_valid; /* Public command-error fields present, not a raw body. */
    M2HtcDiagnostic htc;
    M2ChannelDiagnostic channel;
    M2Endpoint endpoints[M2_ENDPOINTS];
    uint16_t channels[M2_CHANNELS];
    M2Ap aps[M2_AP_MAX];
} M2Result;
typedef struct {
    const M1Link *link;
    const M2Profile *profile;
    const M2Config *config;
    void (*stage_changed)(M2Stage);
    M2Result result;
    uint32_t started, lookahead,service_start,service_ms;
    uint8_t tx[M2_PACKET_MAX], rx[M2_PACKET_MAX];
    /* Optional synchronous, read-only observer after successful WMI decoding.
     * Borrowed body expires on return; no transport calls/reentrancy allowed. */
    void (*observe)(void *,const uint8_t *,size_t);
    void *observe_ctx;
    bool service_active; /* Includes persistent service (service_ms == 0). */
    bool recovering; /* Only while old data is discarded before a fresh association. */
    uint32_t recovery_discarded;
} M2Radio;

const M2Profile *m2_profile(void);
unsigned m2_parse_config(const char *data,size_t size,M2Config *out);
bool m2_sha256(const void *data,size_t size,uint8_t digest[32]);
M2Error m2_verify_firmware(const M2Profile *,const M2Firmware *,uint8_t *verified);
bool m2_lz_size(const uint8_t *,size_t,size_t limit,uint32_t *expanded);
M2Error m2_run(M2Radio *,const M1Link *,const M1Result *,const M2Profile *,
               const M2Firmware *,const M2Config *,void (*stage)(M2Stage));
M2Error m2_run_observed(M2Radio *,const M1Link *,const M1Result *,const M2Profile *,
               const M2Firmware *,const M2Config *,void (*stage)(M2Stage),
               void (*observe)(void *,const uint8_t *,size_t),void *);
/* Borrowed live transport, still inside the M1 continuation.
 * CREDIT means nothing submitted; caller must pump RX and retry
 * within its deadline. RX timeout means no frame; other errors terminate. */
M2Error m2_control_try(M2Radio *,uint16_t,const uint8_t *,size_t);
M2Error m2_data_try(M2Radio *,uint8_t,const uint8_t *,size_t);
M2Error m2_receive(M2Radio *,uint32_t,uint8_t *,const uint8_t **,size_t *);
/* One-shot transition only after a completed, validated scan. Bootstrap retains45s;
 * zero milliseconds selects persistent service; nonzero keeps a finite diagnostic
 * deadline. Every SDIO/credit wait retains its own deadline. An absent AP is a
 * valid completed scan, allowing persistent discovery before first connection. */
bool m2_begin_service(M2Radio *,uint32_t milliseconds);
/* Drained FTP/IP/auth owners only; retains live HTC credits/endpoints/firmware.
 * Disconnect, delete volatile key slots 0..3, restore allowed channel list and
 * passive scan. Never renews a finite diagnostic deadline. On error only
 * AP absence may rescan; timeout may reset through M1, other errors terminate. */
M2Error m2_rescan(M2Radio *,const M2Config *,void (*observe)(void *,const uint8_t *,size_t),void *);
unsigned m3_parse_config(const char *,size_t,M2Config *);
const char *m2_error_name(M2Error);
const char *m2_stage_name(M2Stage);
const char *m2_htc_check_name(M2HtcCheck);
const char *m2_channel_check_name(M2ChannelCheck);
/* Actual wire decoders, also exercised directly by sanitizer/fuzz host tests.
 * On errors the caller must terminate the session, never continue with state. */
M2Error m2_decode_htc(M2Radio *,const uint8_t *,size_t,uint8_t *,const uint8_t **,size_t *);
M2Error m2_decode_wmi(M2Radio *,const uint8_t *,size_t);
/* Native SD loader: fixed filenames, static cache-aligned buffers, exact sizes.
 * Returns the actual filesystem error (or explicit size/short-read error).
 * It performs no radio operation. Firmware is hashed again by m2_run. */
uint32_t m2_load_native(M2Firmware *,uint8_t *failed_blob);
