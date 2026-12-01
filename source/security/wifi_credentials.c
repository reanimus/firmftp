/* SPDX-License-Identifier: GPL-3.0-only */
#include "wifi_credentials.h"
#include "wifi_auth.h"
#include <string.h>

static bool nonzero(const uint8_t *p, size_t n) {
  unsigned v = 0;
  for (size_t i = 0; i < n; ++i) {
    v |= p[i];
  }
  return v != 0;
}

bool wifi_authfile_valid(const uint8_t *p,
                         size_t n,
                         const WifiConfig *wifi_config) {
  if (!p || n != WIFI_AUTH_FILE_SIZE || !wifi_config ||
      !wifi_config->ssid_length || wifi_config->ssid_length > 32 ||
      memcmp(p, "FFM3AUTH", 8) || p[8] != 1 ||
      p[9] != wifi_config->ssid_length || p[10] != WIFI_NONCE_COUNT ||
      (p[11] != WIFI_AUTH_PMK && p[11] != WIFI_AUTH_PASSPHRASE) ||
      !nonzero(p + 12, 16) ||
      memcmp(p + 28, wifi_config->ssid, wifi_config->ssid_length) ||
      nonzero(p + 28 + wifi_config->ssid_length,
              32 - wifi_config->ssid_length) ||
      (nonzero(p + 60, 32) != (p[11] == WIFI_AUTH_PMK))) {
    return false;
  }
  uint8_t digest[32];
  bool valid =
      radio_sha256(p, n - 32, digest) && wifi_equal(digest, p + n - 32, 32);
  wifi_secret_clear(digest, 32);
  if (!valid) {
    return false;
  }
  for (unsigned i = 0; i < WIFI_NONCE_COUNT; ++i) {
    const uint8_t *nonce = p + 92 + 32 * i;
    if (!nonzero(nonce, 32)) {
      return false;
    }
    for (unsigned j = 0; j < i; ++j) {
      if (wifi_equal(nonce, p + 92 + 32 * j, 32)) {
        return false;
      }
    }
  }
  return true;
}

WifiCredentialError wifi_take_credentials(
    const uint8_t *p,
    size_t n,
    const WifiConfig *wifi_config,
    const uint8_t *psk,
    size_t pn,
    const WifiNonceIo *io,
    WifiAuthMaterial *out,
    WifiCredentialResult *credential_result) {
  if (out) {
    wifi_secret_clear(out, sizeof(*out));
  }
  if (!credential_result) {
    return WIFI_CREDENTIAL_ARGUMENT;
  }
  memset(credential_result, 0, sizeof(*credential_result));
  credential_result->slot = UINT8_MAX;
  if (!out || !io || !io->reserve || !io->ticks || !io->cancel ||
      !io->ticks_per_ms || io->ticks_per_ms > UINT32_MAX / 20000) {
    return credential_result->error = WIFI_CREDENTIAL_ARGUMENT;
  }
  if (!wifi_authfile_valid(p, n, wifi_config)) {
    return credential_result->error = WIFI_CREDENTIAL_FORMAT;
  }
  size_t password_bytes = 0;
  if (p[11] == WIFI_AUTH_PASSPHRASE) {
    if (!wifi_passphrase_length(psk, pn, &password_bytes)) {
      return credential_result->error = WIFI_CREDENTIAL_PASSPHRASE;
    }
  } else if (psk || pn) {
    return credential_result->error = WIFI_CREDENTIAL_ARGUMENT;
  }
  uint32_t start = io->ticks(io->ctx);
  for (unsigned i = 0; i < WIFI_NONCE_COUNT; ++i) {
    if (io->cancel(io->ctx)) {
      return credential_result->error = WIFI_CREDENTIAL_CANCELLED;
    }
    if ((uint32_t)(io->ticks(io->ctx) - start) >= 5000 * io->ticks_per_ms) {
      return credential_result->error = WIFI_CREDENTIAL_TIMEOUT;
    }
    WifiReserveResult status = io->reserve(io->ctx, p + 12, i);
    if (status == WIFI_ALREADY_USED) {
      continue;
    }
    if (status != WIFI_RESERVED) {
      return credential_result->error = WIFI_CREDENTIAL_IO;
    }
    credential_result->slot = (uint8_t)i;
    credential_result->reserved = true;
    // Even cancellation after durable reservation consumes this nonce.
    if (io->cancel(io->ctx)) {
      return credential_result->error = WIFI_CREDENTIAL_CANCELLED;
    }
    if ((uint32_t)(io->ticks(io->ctx) - start) >= 5000 * io->ticks_per_ms) {
      return credential_result->error = WIFI_CREDENTIAL_TIMEOUT;
    }
    memcpy(out->nonce, p + 92 + 32 * i, 32);
    if (p[11] == WIFI_AUTH_PASSPHRASE) {
      credential_result->error = wifi_derive_pmk(psk,
                                                 password_bytes,
                                                 wifi_config->ssid,
                                                 wifi_config->ssid_length,
                                                 io,
                                                 out->pmk);
      if (credential_result->error) {
        wifi_secret_clear(out, sizeof(*out));
        return credential_result->error;
      }
      credential_result->passphrase_derived = true;
    } else {
      memcpy(out->pmk, p + 60, 32);
    }
    return WIFI_CREDENTIAL_OK;
  }
  return credential_result->error = WIFI_CREDENTIAL_EXHAUSTED;
}

WifiCredentialError wifi_take_nonce(const uint8_t *p,
                                    size_t n,
                                    const WifiConfig *wifi_config,
                                    const WifiNonceIo *io,
                                    WifiAuthMaterial *out,
                                    WifiCredentialResult *credential_result) {
  return wifi_take_credentials(
      p, n, wifi_config, NULL, 0, io, out, credential_result);
}

const char *wifi_credential_error_name(WifiCredentialError e) {
  static const char *const names[] = {"OK",
                                      "ARGUMENT",
                                      "FORMAT",
                                      "NONCES_EXHAUSTED",
                                      "SD_IO",
                                      "CANCELLED",
                                      "TIMEOUT",
                                      "PASSPHRASE_FORMAT",
                                      "KEY_DERIVE",
                                      "DEVICE_ENTROPY"};
  return (unsigned)e < sizeof(names) / sizeof(*names) ? names[e] : "UNKNOWN";
}

WifiCredentialError wifi_device_credentials(
    const uint8_t *p,
    size_t n,
    const WifiConfig *wifi_config,
    const uint8_t *psk,
    size_t pn,
    const WifiNonceIo *io,
    const WifiEntropyIo *entropy_io,
    WifiAuthMaterial *out,
    WifiCredentialResult *credential_result) {
  if (out) {
    wifi_secret_clear(out, sizeof(*out));
  }
  if (!credential_result) {
    return WIFI_CREDENTIAL_ARGUMENT;
  }
  memset(credential_result, 0, sizeof(*credential_result));
  credential_result->slot = UINT8_MAX;
  if (!out || !wifi_config || !wifi_config->ssid_length ||
      wifi_config->ssid_length > 32 || !io || !entropy_io) {
    return credential_result->error = WIFI_CREDENTIAL_ARGUMENT;
  }
  bool derive = wifi_config->plaintext_credentials;
  if (derive) {
    if (p || n) {
      return credential_result->error = WIFI_CREDENTIAL_ARGUMENT;
    }
  } else {
    if (!wifi_authfile_valid(p, n, wifi_config)) {
      return credential_result->error = WIFI_CREDENTIAL_FORMAT;
    }
    derive = p[11] == WIFI_AUTH_PASSPHRASE;
  }
  if (derive && !psk) {
    return credential_result->error = WIFI_CREDENTIAL_PASSPHRASE;
  }
  if (!derive && (psk || pn)) {
    return credential_result->error = WIFI_CREDENTIAL_ARGUMENT;
  }
  return wifi_inline_credentials(wifi_config,
                                 derive ? psk : NULL,
                                 derive ? pn : 0,
                                 derive ? NULL : p + 60,
                                 NULL,
                                 io,
                                 entropy_io,
                                 out,
                                 credential_result);
}

WifiCredentialError wifi_inline_credentials(
    const WifiConfig *wifi_config,
    const uint8_t *psk,
    size_t pn,
    const uint8_t *pmk,
    const uint8_t *wep_key,
    const WifiNonceIo *io,
    const WifiEntropyIo *entropy_io,
    WifiAuthMaterial *out,
    WifiCredentialResult *credential_result) {
  if (out) {
    wifi_secret_clear(out, sizeof(*out));
  }
  if (!credential_result) {
    return WIFI_CREDENTIAL_ARGUMENT;
  }
  memset(credential_result, 0, sizeof(*credential_result));
  credential_result->slot = UINT8_MAX;
  if (!out || !wifi_config || !wifi_config->ssid_length ||
      wifi_config->ssid_length > 32 || !io || !entropy_io) {
    return credential_result->error = WIFI_CREDENTIAL_ARGUMENT;
  }
  bool wep = wifi_config->security == WIFI_SECURITY_WEP;
  bool open = wifi_config->security == WIFI_SECURITY_OPEN;
  if (open) {
    if (psk || pn || pmk || wep_key) {
      return credential_result->error = WIFI_CREDENTIAL_ARGUMENT;
    }
  } else if (wep) {
    if (!wep_key || psk || pn || pmk || wifi_config->wep_key_index > 3 ||
        (wifi_config->wep_key_size != 5 && wifi_config->wep_key_size != 13 &&
         wifi_config->wep_key_size != 16)) {
      return credential_result->error = WIFI_CREDENTIAL_ARGUMENT;
    }
  } else if (wep_key || (!!psk == !!pmk) || (!psk && pn)) {
    return credential_result->error = WIFI_CREDENTIAL_ARGUMENT;
  }
  bool derive = psk != NULL;
  size_t password_bytes = 0;
  if (wep) {
    memcpy(out->wep_key, wep_key, wifi_config->wep_key_size);
  } else if (derive) {
    if (!wifi_passphrase_length(psk, pn, &password_bytes)) {
      return credential_result->error = WIFI_CREDENTIAL_PASSPHRASE;
    }
    credential_result->error = wifi_derive_pmk(psk,
                                               password_bytes,
                                               wifi_config->ssid,
                                               wifi_config->ssid_length,
                                               io,
                                               out->pmk);
    if (credential_result->error) {
      goto failed;
    }
    credential_result->passphrase_derived = true;
  } else if (!open) {
    if (psk || pn) {
      return credential_result->error = WIFI_CREDENTIAL_ARGUMENT;
    }
    memcpy(out->pmk, pmk, 32);
  }
  // Open profiles still require fresh device entropy for TCP/IP seeding.
  // Their zero PMK is not a security credential and is never sent to the radio.
  if (wifi_entropy_nonce(entropy_io, out->nonce, &credential_result->entropy)) {
    credential_result->error = WIFI_CREDENTIAL_ENTROPY;
    goto failed;
  }
  credential_result->device_nonce = true;
  return WIFI_CREDENTIAL_OK;
failed:
  wifi_secret_clear(out, sizeof(*out));
  return credential_result->error;
}

bool wifi_auth_from_credentials(WifiAuth *auth,
                                const WifiConfig *config,
                                const WifiAuthMaterial *material) {
  if (!auth) {
    return false;
  }
  if (!config || !material ||
      !wifi_auth_init(auth, material->pmk, material->nonce) ||
      !wifi_auth_security(auth, config->security) ||
      (config->security == WIFI_SECURITY_WEP &&
       !wifi_auth_wep_key(auth,
                          material->wep_key,
                          config->wep_key_size,
                          config->wep_key_index))) {
    wifi_auth_clear(auth);
    return false;
  }
  return true;
}
