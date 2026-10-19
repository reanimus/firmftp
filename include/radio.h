/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "sdio.h"

/* All calls run synchronously in ARM11 application context. The owner retains
 * the link, immutable firmware and this workspace for the complete call.
 * No interrupts, DMA, allocation, filesystem calls, or raw packet logging.
 * RX/TX storage is reused only after the synchronous SDIO operation returns.
 * See docs/M2-RADIO.md for the pinned wire/register sources and experiments. */
#define RADIO_PACKET_MAX 2048u
#define RADIO_ENDPOINTS 8u /* Host table bound; target READY may advertise more. */
#define RADIO_CHANNELS 32u
#define RADIO_AP_MAX 32u
#define RADIO_SESSION_MS 45000u
typedef enum {
    RADIO_OK, RADIO_ARGUMENT, RADIO_UNSUPPORTED, RADIO_FIRMWARE_SIZE, RADIO_FIRMWARE_HASH, RADIO_FIRMWARE_FORMAT,
    RADIO_CANCELLED, RADIO_SESSION_TIMEOUT, RADIO_IO, RADIO_NOT_COLD,
    RADIO_BMI_CREDIT_TIMEOUT, RADIO_BMI_RESPONSE_TIMEOUT, RADIO_BMI_FORMAT,
    RADIO_TARGET_RANGE, RADIO_BOARD_TIMEOUT, RADIO_BOARD_INVALID,
    RADIO_HTC_TIMEOUT, RADIO_HTC_FORMAT, RADIO_HTC_SERVICE, RADIO_HTC_CREDITS,
    RADIO_WMI_TIMEOUT, RADIO_WMI_FORMAT, RADIO_WMI_COMMAND_ERROR, RADIO_TARGET_ERROR,
    RADIO_CHANNEL_LIST, RADIO_SCAN_TIMEOUT, RADIO_SCAN_FAILED, RADIO_NO_NETWORKS,
    RADIO_AP_NOT_FOUND, RADIO_AP_UNCONFIGURED
} RadioError;
typedef enum {
    RADIO_VALIDATE, RADIO_COLD_STATE, RADIO_TARGET_INFO, RADIO_CLOCKS, RADIO_HELPER_LOAD,
    RADIO_HELPER_EXECUTE, RADIO_MAIN_LOAD, RADIO_DATASET_LOAD, RADIO_BMI_HANDOFF,
    RADIO_BOARD_READY, RADIO_HTC_READY, RADIO_HTC_CONNECT, RADIO_HTC_SETUP,
    RADIO_WMI_READY, RADIO_CHANNEL_QUERY, RADIO_PASSIVE_SCAN, RADIO_SCAN_COMPLETE,
    RADIO_STAGE_COUNT
} RadioStage;
/* Failed HTC validation rule, independent of the high-level boot stage.
 * Diagnostic framing/control fields only; never retain packet payloads. */
typedef enum {
    RADIO_HTC_CHECK_NONE, RADIO_HTC_CHECK_LOOKAHEAD, RADIO_HTC_CHECK_LOOKAHEAD_MATCH,
    RADIO_HTC_CHECK_HEADER, RADIO_HTC_CHECK_ENDPOINT, RADIO_HTC_CHECK_TRAILER,
    RADIO_HTC_CHECK_CREDIT_REPORT, RADIO_HTC_CHECK_READY_ENDPOINT, RADIO_HTC_CHECK_READY_LENGTH,
    RADIO_HTC_CHECK_READY_ID, RADIO_HTC_CHECK_READY_CREDITS, RADIO_HTC_CHECK_READY_CREDIT_SIZE,
    RADIO_HTC_CHECK_READY_ENDPOINTS, RADIO_HTC_CHECK_SERVICE
} RadioHtcCheck;
typedef struct {
    RadioHtcCheck check;
    uint32_t lookahead, header;
    uint16_t payload_bytes, control_id, ready_credits, ready_credit_size;
    uint16_t service_id, service_max_message;
    uint8_t control[2], ready_endpoints;
    uint8_t service_status, service_endpoint;
    bool header_valid, control_valid, ready_valid, service_valid;
} RadioHtcDiagnostic;
/* Last channel-list reply only; public format metadata, never a raw WMI body.
 * Validity flags mean a field was present, not that the candidate was accepted. */
typedef enum {
    RADIO_CHANNEL_CHECK_NONE, RADIO_CHANNEL_CHECK_STATE, RADIO_CHANNEL_CHECK_HEADER,
    RADIO_CHANNEL_CHECK_COUNT, RADIO_CHANNEL_CHECK_LENGTH, RADIO_CHANNEL_CHECK_FREQUENCY,
    RADIO_CHANNEL_CHECK_DUPLICATE
} RadioChannelCheck;
typedef struct {
    RadioChannelCheck check;
    uint16_t payload_bytes, expected_bytes, frequency;
    uint8_t reserved, count, entry_index;
    bool header_valid, entry_valid;
} RadioChannelDiagnostic;
typedef struct { const char *name; uint32_t size; uint8_t sha256[32]; } RadioBlobSpec;
typedef struct {
    const char *id;
    uint16_t vendor, device;
    uint32_t chip_id, bmi_version, bmi_type, hi, ram_start, ram_end;
    uint32_t helper_load, helper_execute, helper_parameter, main_load, dataset_load;
    RadioBlobSpec blobs[4]; /* database, main, helper code, helper data */
} RadioProfile;
typedef struct { const uint8_t *data[4]; size_t size[4]; } RadioFirmware;
typedef struct {
    bool allow_log_write;
    bool plaintext_credentials; /* Legacy wifi_auth=passphrase; otherwise legacy auth file. */
    uint8_t ssid[32], ssid_length; /* Only compared locally; never logged. */
} WifiConfig;
typedef struct {
    uint8_t bssid[6]; /* Private, retained only to deduplicate this scan. */
    uint16_t frequency;
    int16_t rssi;
    uint8_t security; /* capability privacy bit / RSN IE, not authentication. */
    bool target_match;
} RadioAp;
typedef struct { uint16_t service, max_message, debt; } RadioEndpoint;
typedef struct {
    RadioError error;
    RadioStage stage;
    uint32_t elapsed_ticks, stage_ticks[RADIO_STAGE_COUNT];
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
    RadioHtcDiagnostic htc;
    RadioChannelDiagnostic channel;
    RadioEndpoint endpoints[RADIO_ENDPOINTS];
    uint16_t channels[RADIO_CHANNELS];
    RadioAp aps[RADIO_AP_MAX];
} RadioResult;
typedef struct {
    const SdioLink *link;
    const RadioProfile *profile;
    const WifiConfig *config;
    void (*stage_changed)(RadioStage);
    RadioResult result;
    uint32_t started, lookahead,service_start,service_ms;
    uint8_t tx[RADIO_PACKET_MAX], rx[RADIO_PACKET_MAX];
    /* Optional synchronous, read-only observer after successful WMI decoding.
     * Borrowed body expires on return; no transport calls/reentrancy allowed. */
    void (*observe)(void *,const uint8_t *,size_t);
    void *observe_ctx;
    bool service_active; /* Includes persistent service (service_ms == 0). */
    bool recovering; /* Only while old data is discarded before a fresh association. */
    uint32_t recovery_discarded;
} RadioTransport;

const RadioProfile *radio_profile(void);
unsigned wifi_parse_scan_config(const char *data,size_t size,WifiConfig *out);
bool radio_sha256(const void *data,size_t size,uint8_t digest[32]);
RadioError radio_verify_firmware(const RadioProfile *,const RadioFirmware *,uint8_t *verified);
bool radio_lz_size(const uint8_t *,size_t,size_t limit,uint32_t *expanded);
RadioError radio_run(RadioTransport *,const SdioLink *,const SdioResult *,const RadioProfile *,
               const RadioFirmware *,const WifiConfig *,void (*stage)(RadioStage));
RadioError radio_run_observed(RadioTransport *,const SdioLink *,const SdioResult *,const RadioProfile *,
               const RadioFirmware *,const WifiConfig *,void (*stage)(RadioStage),
               void (*observe)(void *,const uint8_t *,size_t),void *);
/* Borrowed live transport, still inside the SDIO continuation.
 * CREDIT means nothing submitted; caller must pump RX and retry
 * within its deadline. RX timeout means no frame; other errors terminate. */
RadioError radio_control_try(RadioTransport *,uint16_t,const uint8_t *,size_t);
RadioError radio_data_try(RadioTransport *,uint8_t,const uint8_t *,size_t);
RadioError radio_receive(RadioTransport *,uint32_t,uint8_t *,const uint8_t **,size_t *);
/* One-shot transition only after a completed, validated scan. Bootstrap retains45s;
 * zero milliseconds selects persistent service; nonzero keeps a finite diagnostic
 * deadline. Every SDIO/credit wait retains its own deadline. An absent AP is a
 * valid completed scan, allowing persistent discovery before first connection. */
bool radio_begin_service(RadioTransport *,uint32_t milliseconds);
/* Drained FTP/IP/auth owners only; retains live HTC credits/endpoints/firmware.
 * Disconnect, delete volatile key slots 0..3, restore allowed channel list and
 * passive scan. Never renews a finite diagnostic deadline. On error only
 * AP absence may rescan; timeout may reset through SDIO, other errors terminate. */
RadioError radio_rescan(RadioTransport *,const WifiConfig *,void (*observe)(void *,const uint8_t *,size_t),void *);
unsigned wifi_parse_config(const char *,size_t,WifiConfig *);
const char *radio_error_name(RadioError);
const char *radio_stage_name(RadioStage);
const char *radio_htc_check_name(RadioHtcCheck);
const char *radio_channel_check_name(RadioChannelCheck);
/* Actual wire decoders, also exercised directly by sanitizer/fuzz host tests.
 * On errors the caller must terminate the session, never continue with state. */
RadioError radio_decode_htc(RadioTransport *,const uint8_t *,size_t,uint8_t *,const uint8_t **,size_t *);
RadioError radio_decode_wmi(RadioTransport *,const uint8_t *,size_t);
/* Native SD loader: fixed filenames, static cache-aligned buffers, exact sizes.
 * Returns the actual filesystem error (or explicit size/short-read error).
 * It performs no radio operation. Firmware is hashed again by radio_run. */
uint32_t radio_load_native(RadioFirmware *,uint8_t *failed_blob);
