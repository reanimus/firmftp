/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "wifi_security.h"
#include "sdio.h"
#include "radio_trace.h"

// All calls run synchronously in ARM11 application context. The owner retains
// the link, immutable firmware and this workspace for the complete call.
// No interrupts, DMA, allocation, filesystem calls, or raw packet logging.
// RX/TX storage is reused only after the synchronous SDIO operation returns.
// See docs/RADIO.md for the pinned wire/register sources and scan policy.
#define RADIO_PACKET_MAX 2048u
#define RADIO_ENDPOINTS \
  8u /* Host table bound; target READY may advertise more. */
#define RADIO_CHANNELS 32u
#define RADIO_AP_MAX 32u
#define RADIO_SESSION_MS 45000u
typedef enum {
  RADIO_OK,
  RADIO_ARGUMENT,
  RADIO_UNSUPPORTED,
  RADIO_FIRMWARE_SIZE,
  RADIO_FIRMWARE_HASH,
  RADIO_FIRMWARE_FORMAT,
  RADIO_CANCELLED,
  RADIO_SESSION_TIMEOUT,
  RADIO_IO,
  RADIO_NOT_COLD,
  RADIO_BMI_CREDIT_TIMEOUT,
  RADIO_BMI_RESPONSE_TIMEOUT,
  RADIO_BMI_FORMAT,
  RADIO_TARGET_RANGE,
  RADIO_BOARD_TIMEOUT,
  RADIO_BOARD_INVALID,
  RADIO_HTC_TIMEOUT,
  RADIO_HTC_FORMAT,
  RADIO_HTC_SERVICE,
  RADIO_HTC_CREDITS,
  RADIO_WMI_TIMEOUT,
  RADIO_WMI_FORMAT,
  RADIO_WMI_COMMAND_ERROR,
  RADIO_TARGET_ERROR,
  RADIO_CHANNEL_LIST,
  RADIO_SCAN_TIMEOUT,
  RADIO_SCAN_FAILED,
  RADIO_NO_NETWORKS,
  RADIO_AP_NOT_FOUND,
  RADIO_AP_UNCONFIGURED
} RadioError;

typedef enum {
  RADIO_VALIDATE,
  RADIO_COLD_STATE,
  RADIO_TARGET_INFO,
  RADIO_CLOCKS,
  RADIO_HELPER_LOAD,
  RADIO_HELPER_EXECUTE,
  RADIO_MAIN_LOAD,
  RADIO_DATASET_LOAD,
  RADIO_BMI_HANDOFF,
  RADIO_BOARD_READY,
  RADIO_HTC_READY,
  RADIO_HTC_CONNECT,
  RADIO_HTC_SETUP,
  RADIO_WMI_READY,
  RADIO_CHANNEL_QUERY,
  RADIO_SCAN,
  RADIO_SCAN_COMPLETE,
  RADIO_STAGE_COUNT
} RadioStage;

// Failed HTC validation rule, independent of the high-level boot stage.
// Diagnostic framing/control fields only; never retain packet payloads.
typedef enum {
  RADIO_HTC_CHECK_NONE,
  RADIO_HTC_CHECK_LOOKAHEAD,
  RADIO_HTC_CHECK_LOOKAHEAD_MATCH,
  RADIO_HTC_CHECK_HEADER,
  RADIO_HTC_CHECK_ENDPOINT,
  RADIO_HTC_CHECK_TRAILER,
  RADIO_HTC_CHECK_CREDIT_REPORT,
  RADIO_HTC_CHECK_READY_ENDPOINT,
  RADIO_HTC_CHECK_READY_LENGTH,
  RADIO_HTC_CHECK_READY_ID,
  RADIO_HTC_CHECK_READY_CREDITS,
  RADIO_HTC_CHECK_READY_CREDIT_SIZE,
  RADIO_HTC_CHECK_READY_ENDPOINTS,
  RADIO_HTC_CHECK_SERVICE
} RadioHtcCheck;

typedef struct {
  RadioHtcCheck check;
  uint32_t lookahead;
  uint32_t header;
  uint16_t payload_bytes;
  uint16_t control_id;
  uint16_t ready_credits;
  uint16_t ready_credit_size;
  uint16_t service_id;
  uint16_t service_max_message;
  uint8_t control[2];
  uint8_t ready_endpoints;
  uint8_t service_status;
  uint8_t service_endpoint;
  bool header_valid;
  bool control_valid;
  bool ready_valid;
  bool service_valid;
} RadioHtcDiagnostic;

// Last channel-list reply only; public format metadata, never a raw WMI body.
// Validity flags mean a field was present, not that the candidate was accepted.
typedef enum {
  RADIO_CHANNEL_CHECK_NONE,
  RADIO_CHANNEL_CHECK_STATE,
  RADIO_CHANNEL_CHECK_HEADER,
  RADIO_CHANNEL_CHECK_COUNT,
  RADIO_CHANNEL_CHECK_LENGTH,
  RADIO_CHANNEL_CHECK_FREQUENCY,
  RADIO_CHANNEL_CHECK_DUPLICATE
} RadioChannelCheck;

typedef struct {
  RadioChannelCheck check;
  uint16_t payload_bytes;
  uint16_t expected_bytes;
  uint16_t frequency;
  uint8_t reserved;
  uint8_t count;
  uint8_t entry_index;
  bool header_valid;
  bool entry_valid;
} RadioChannelDiagnostic;

typedef struct {
  const char *name;
  uint32_t size;
  uint8_t sha256[32];
} RadioBlobSpec;

typedef struct {
  const char *id;
  uint16_t vendor;
  uint16_t device;
  uint32_t chip_id;
  uint32_t bmi_version;
  uint32_t bmi_type;
  uint32_t hi;
  uint32_t ram_start;
  uint32_t ram_end;
  uint32_t helper_load;
  uint32_t helper_execute;
  uint32_t helper_parameter;
  uint32_t main_load;
  uint32_t dataset_load;
  RadioBlobSpec blobs[4]; /* database, main, helper code, helper data */
} RadioProfile;

typedef struct {
  const uint8_t *data[4];
  size_t size[4];
  bool from_nand;
  uint32_t nwm_version;
  uint32_t nand_keys_loaded;
} RadioFirmware;

typedef struct {
  bool allow_log_write;
  WifiSecurity security;
  uint8_t wep_key_size;
  uint8_t wep_key_index;
  bool wep_shared_auth;
  bool plaintext_credentials; /* Legacy wifi_auth=passphrase; otherwise legacy
                                 auth file. */
  uint8_t ssid[32], ssid_length; /* Private; directed probes transmit configured
                                    SSIDs. Never logged. */
} WifiConfig;

// Native NWM has discovery slots 1..5; slot 0 belongs to association. Up to
// six saved profiles are scanned in bounded batches, deduplicating SSID bytes.
enum {
  RADIO_SCAN_NETWORK_MAX = 6,
  RADIO_SCAN_PROBE_SLOTS = 5
};
typedef struct {
  unsigned count;
  const WifiConfig *networks[RADIO_SCAN_NETWORK_MAX];
} RadioScanPlan;

typedef struct {
  uint8_t bssid[6]; /* Private, retained only to deduplicate this scan. */
  uint16_t frequency;
  int16_t rssi;
  uint8_t security; /* capability privacy bit / RSN IE, not authentication. */
  bool target_match;
} RadioAp;

typedef struct {
  uint16_t service;
  uint16_t max_message;
  uint16_t debt;
} RadioEndpoint;

typedef struct {
  RadioError error;
  RadioStage stage;
  uint32_t elapsed_ticks;
  uint32_t stage_ticks[RADIO_STAGE_COUNT];
  uint32_t bmi_version;
  uint32_t bmi_type;
  uint32_t bmi_commands;
  uint32_t bmi_last_command;
  uint32_t upload_bytes;
  uint32_t expanded_bytes;
  uint32_t helper_result;
  uint32_t board_before;
  uint32_t board_after;
  uint32_t board_pointer;
  uint32_t wmi_version;
  uint32_t scan_status;
  uint32_t rx_packets;
  uint32_t tx_packets;
  uint32_t unknown_events;
  uint16_t wmi_version12;
  uint16_t wmi_version14;
  uint16_t last_event;
  uint16_t last_event_size;
  uint16_t wmi_command_error_id;
  uint8_t wmi_command_error_code;
  uint16_t credit_total;
  uint16_t credit_available;
  uint16_t credit_size;
  uint32_t credit_returned;
  uint8_t max_endpoints;
  uint8_t control_endpoint;
  uint8_t verified_blobs;  // Structurally checked blobs, including unfamiliar
                           // versions.
  uint8_t
      firmware_mismatch_mask;  // Bit per blob that differs from the reference.
  uint8_t phy;
  uint8_t host_status;
  uint8_t cpu_status;
  uint8_t error_status;
  uint8_t count_status;
  uint8_t lookahead_valid;
  uint8_t channel_count;
  uint8_t ap_count;
  uint8_t target_count;
  uint16_t bss_events;
  uint16_t ap_overflow;
  uint32_t rejected_bss; /* Saturating count, reset for each scan. */
  bool htc_ready;
  bool wmi_ready;
  bool channels_ready;
  bool scan_done;
  bool wmi_command_error_valid; /* Public command-error fields present, not a
                                   raw body. */
  RadioHtcDiagnostic htc;
  RadioChannelDiagnostic channel;
  RadioEndpoint endpoints[RADIO_ENDPOINTS];
  uint16_t channels[RADIO_CHANNELS];
  RadioAp aps[RADIO_AP_MAX];
} RadioResult;

typedef struct RadioTransport {
  const SdioLink *link;
  const RadioProfile *profile;
  const WifiConfig *config;
  const RadioScanPlan *scan_plan;
  void (*stage_changed)(RadioStage);
  RadioResult result;
  uint32_t started;
  uint32_t lookahead;
  uint32_t service_start;
  uint32_t service_ms;
  uint8_t tx[RADIO_PACKET_MAX];
  uint8_t rx[RADIO_PACKET_MAX];
  // Set by each WMI decode; rejected BSS events must not reach observers.
  bool event_ignored;
  // Optional synchronous, read-only observer after successful WMI decoding.
  // Borrowed body expires on return; no transport calls/reentrancy allowed.
  void (*observe)(void *, const uint8_t *, size_t);
  void *observe_ctx;
  bool service_active; /* Includes persistent service (service_ms == 0). */
  bool recovering;     /* Only while old data is discarded before a fresh
                          association. */
  uint32_t recovery_discarded;
  // Submitted implicit best-effort stream, retained across clean rescans.
  // Cleared only by a validated timeout event or full transport initialization;
  // this is host protocol state, not a firmware acknowledgment.
  bool best_effort_stream;
#if FIRMFTP_RADIO_TRACE
  RadioTrace trace;
#endif
} RadioTransport;

const RadioProfile *radio_profile(void);
unsigned wifi_parse_scan_config(const char *data, size_t size, WifiConfig *out);
bool radio_sha256(const void *data, size_t size, uint8_t digest[32]);
// Reference hashes identify tested bytes; mismatches are advisory, not errors.
// Main firmware may vary in size within the input/target expansion limits.
bool radio_firmware_size_valid(const RadioProfile *profile,
                               unsigned blob,
                               size_t size);
RadioError radio_verify_firmware(const RadioProfile *profile,
                                 const RadioFirmware *firmware,
                                 uint8_t *verified,
                                 uint8_t *mismatch_mask);
bool radio_lz_size(const uint8_t *p,
                   size_t n,
                   size_t limit,
                   uint32_t *expanded);
RadioError radio_run(RadioTransport *transport,
                     const SdioLink *link,
                     const SdioResult *probe_result,
                     const RadioProfile *profile,
                     const RadioFirmware *firmware,
                     const WifiConfig *config,
                     void (*notify)(RadioStage));
// scan_plan and its profiles are borrowed through the synchronous scan. NULL
// or an empty plan retains passive diagnostic discovery. Nonempty plans probe
// only those exact SSIDs, on the firmware's permitted channels; all batches
// must complete before selection/association. No observer may mutate the plan.
RadioError radio_run_observed(RadioTransport *transport,
                              const SdioLink *link,
                              const SdioResult *probe_result,
                              const RadioProfile *profile,
                              const RadioFirmware *firmware,
                              const WifiConfig *config,
                              void (*notify)(RadioStage),
                              void (*observe)(void *, const uint8_t *, size_t),
                              void *ctx,
                              const RadioScanPlan *scan_plan);
// Borrowed live transport, still inside the SDIO continuation.
// CREDIT means nothing submitted; caller must pump RX and retry
// within its deadline. RX timeout means no frame; other errors terminate.
// The native 63-byte implicit BE CREATE tuple is idempotent for this transport.
// Data TX restores an expired BE stream before payload submission, reserving
// credits for both writes. SYNC markers never create streams. Payloads must not
// borrow the transport's private TX scratch, which setup commands overwrite.
RadioError radio_control_try(RadioTransport *transport,
                             uint16_t command,
                             const uint8_t *p,
                             size_t n);
RadioError radio_data_try(RadioTransport *transport,
                          uint8_t ep,
                          const uint8_t *p,
                          size_t n);
RadioError radio_receive(RadioTransport *transport,
                         uint32_t timeout,
                         uint8_t *ep,
                         const uint8_t **p,
                         size_t *n);
// One-shot transition only after a completed, validated scan. Bootstrap
// retains45s; zero milliseconds selects persistent service; nonzero keeps a
// finite diagnostic deadline. Every SDIO/credit wait retains its own deadline.
// An absent AP is a valid completed scan, allowing persistent discovery before
// first connection.
bool radio_begin_service(RadioTransport *transport, uint32_t ms);
// Drained FTP/IP/auth owners only; retains live HTC credits/endpoints/firmware.
// Disconnect, delete volatile key slots 0..3, restore allowed channel list and
// configured scan plan. Never renews a finite diagnostic deadline. On error
// only AP absence may rescan; timeout may reset through SDIO, other errors
// terminate.
RadioError radio_rescan(RadioTransport *transport,
                        const WifiConfig *config,
                        void (*observe)(void *, const uint8_t *, size_t),
                        void *ctx,
                        const RadioScanPlan *scan_plan);
unsigned wifi_parse_optional_config(const char *data,
                                    size_t size,
                                    WifiConfig *out);
unsigned wifi_parse_config(const char *data, size_t size, WifiConfig *out);
const char *radio_error_name(RadioError e);
const char *radio_stage_name(RadioStage s);
const char *radio_htc_check_name(RadioHtcCheck check);
const char *radio_channel_check_name(RadioChannelCheck check);
// Actual wire decoders, also exercised directly by sanitizer/fuzz host tests.
// On errors the caller must terminate the session, never continue with state.
RadioError radio_decode_htc(RadioTransport *transport,
                            const uint8_t *packet,
                            size_t packet_bytes,
                            uint8_t *endpoint,
                            const uint8_t **payload,
                            size_t *length);
// Malformed beacon contents return OK with event_ignored set and no AP updates.
// The caller must skip observers for those events; framing/state errors fail.
RadioError radio_decode_wmi(RadioTransport *transport,
                            const uint8_t *p,
                            size_t n);
// Native SD loader: fixed filenames and bounded, cache-aligned buffers.
// Returns the actual filesystem error (or explicit size/short-read error).
// It performs no radio operation. Firmware is hashed again by radio_run.
uint32_t radio_extract_firmware(const uint8_t *code,
                                size_t size,
                                RadioFirmware *out,
                                bool (*cancel)(void));
// Native loader prefers any explicitly supplied SD blob; incomplete sets fail.
// With no SD blobs it privately reads NWM from NAND, then releases all NAND
// state.
uint32_t radio_load_native(RadioFirmware *out,
                           const char *nand_keys_path,
                           uint8_t *failed_blob,
                           bool (*cancel)(void),
                           void (*progress)(const char *));
