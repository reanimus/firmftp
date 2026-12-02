/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "radio.h"
#include "wifi_auth.h"
#include "wifi_entropy.h"
// Historical auth-file layout, retained for host migration/validation only.
#define WIFI_NONCE_COUNT 32u
#define WIFI_AUTH_FILE_SIZE 1148u
#define WIFI_PSK_FILE_MAX 65u /* 63 printable bytes plus optional CRLF. */
#define WIFI_AUTH_PMK 1u
#define WIFI_AUTH_PASSPHRASE 2u
typedef struct {
  uint8_t pmk[32];
  uint8_t nonce[32];
  // Retained until the auth owner copies it; independent of the wiped INI.
  uint8_t wep_key[16];
} WifiAuthMaterial;

typedef enum {
  WIFI_CREDENTIAL_OK,
  WIFI_CREDENTIAL_ARGUMENT,
  WIFI_CREDENTIAL_FORMAT,
  WIFI_CREDENTIAL_EXHAUSTED,  // Retired pool result; preserve error numbering.
  WIFI_CREDENTIAL_IO,
  WIFI_CREDENTIAL_CANCELLED,
  WIFI_CREDENTIAL_TIMEOUT,
  WIFI_CREDENTIAL_PASSPHRASE,
  WIFI_CREDENTIAL_CRYPTO,
  WIFI_CREDENTIAL_ENTROPY
} WifiCredentialError;

/** Bounded key derivation services; application context, no storage I/O. */
typedef struct {
  void *ctx;
  uint32_t (*ticks)(void *);
  bool (*cancel)(void *);
  uint32_t ticks_per_ms;
} WifiCredentialIo;

typedef struct {
  WifiCredentialError error;
  uint32_t filesystem_error;
  bool passphrase_derived;
  bool device_nonce;
  WifiEntropyResult entropy;
} WifiCredentialResult;

/** Validate historical auth-file bytes for host compatibility checks. The
 * serialized magic, sizes and nonce uniqueness rules are unchanged; this API
 * never consumes a stored nonce. Native configuration uses inline credentials.
 */
bool wifi_authfile_valid(const uint8_t *p,
                         size_t n,
                         const WifiConfig *wifi_config);
bool wifi_passphrase_length(const uint8_t *p, size_t n, size_t *length);
/** PBKDF2-HMAC-SHA1, 4096 rounds. Borrowed inputs must not overlap output.
 * Pumps cancellation at most 32 HMACs apart; independent 30-second deadline.
 * Erases output on failure, including cancellation/timeout.
 */
WifiCredentialError wifi_derive_pmk(const uint8_t *password,
                                    size_t pn,
                                    const uint8_t *ssid,
                                    size_t sn,
                                    const WifiCredentialIo *io,
                                    uint8_t out[32]);
const char *wifi_credential_error_name(WifiCredentialError e);
WifiCredentialError wifi_load_credentials_native(
    const WifiConfig *config,
    const uint8_t *psk,
    size_t pn,
    const uint8_t *pmk,
    const uint8_t *wep_key,
    WifiAuthMaterial *out,
    WifiCredentialResult *credential_result,
    bool (*cancel)(void));

// Legacy compatibility API (host regression coverage): saved-key files
// retain digest/SSID validation. Neither path consumes a host nonce or marker.
// Fresh device entropy is mandatory; no fallback. Inputs borrowed, app context,
// output cleared on every failure; same derivation deadline as above.
WifiCredentialError wifi_device_credentials(
    const uint8_t *p,
    size_t n,
    const WifiConfig *wifi_config,
    const uint8_t *psk,
    size_t pn,
    const WifiCredentialIo *io,
    const WifiEntropyIo *entropy_io,
    WifiAuthMaterial *out,
    WifiCredentialResult *credential_result);

// Inline private configuration: WEP takes only a key of config.wep_key_size
// bytes; WPA takes exactly one passphrase or 32-byte PMK. Inputs and output
// must not overlap. The output owns a copy, so inputs may be erased on return.
// Same on-device entropy, erasure, cancellation and derivation requirements.
/** Open profiles accept no key inputs; still obtain fresh device entropy for
 * TCP/IP. WPA and WEP retain their exact credential requirements. */
WifiCredentialError wifi_inline_credentials(
    const WifiConfig *wifi_config,
    const uint8_t *psk,
    size_t pn,
    const uint8_t *pmk,
    const uint8_t *wep_key,
    const WifiCredentialIo *io,
    const WifiEntropyIo *entropy_io,
    WifiAuthMaterial *out,
    WifiCredentialResult *credential_result);

/** Initialize the auth owner from retained credentials in application context.
 * Copies WEP bytes into its pending key action; never borrows configuration
 * keys. The caller owns material and must erase it after other consumers
 * (TCP/IP seeding) finish. On failure, the auth owner is cleared. */
bool wifi_auth_from_credentials(WifiAuth *auth,
                                const WifiConfig *config,
                                const WifiAuthMaterial *material);
