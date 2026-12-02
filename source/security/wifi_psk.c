/* SPDX-License-Identifier: GPL-3.0-only */
#include "ff_wpa_build.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "includes.h"
#include "common.h"
#include "crypto/sha1.h"
#include "ff_wpa_port.h"
#include "wifi_credentials.h"
#include "wifi_auth.h"
#include <string.h>
#pragma GCC diagnostic pop

bool wifi_passphrase_length(const uint8_t *p, size_t n, size_t *length) {
  if (!length) {
    return false;
  }
  *length = 0;
  if (!p || !n || n > WIFI_PSK_FILE_MAX) {
    return false;
  }
  if (p[n - 1] == '\n') {
    --n;
    if (n && p[n - 1] == '\r') {
      --n;
    }
  }
  if (n < 8 || n > 63) {
    return false;
  }
  for (size_t i = 0; i < n; ++i) {
    if (p[i] < 32 || p[i] > 126) {
      return false;
    }
  }
  *length = n;
  return true; /* Preserve spaces; no trimming or escaping. */
}

typedef struct {
  const WifiCredentialIo *io;
  uint32_t start;
  WifiCredentialError error;
} Derive;

static bool progress(void *ctx) {
  Derive *d = ctx;
  if (d->io->cancel(d->io->ctx)) {
    d->error = WIFI_CREDENTIAL_CANCELLED;
  } else if ((uint32_t)(d->io->ticks(d->io->ctx) - d->start) >=
             30000u * d->io->ticks_per_ms) {
    d->error = WIFI_CREDENTIAL_TIMEOUT;
  }
  return d->error == WIFI_CREDENTIAL_OK;
}

WifiCredentialError wifi_derive_pmk(const uint8_t *password,
                                    size_t pn,
                                    const uint8_t *ssid,
                                    size_t sn,
                                    const WifiCredentialIo *io,
                                    uint8_t out[32]) {
  if (!out) {
    return WIFI_CREDENTIAL_ARGUMENT;
  }
  wifi_secret_clear(out, 32);
  if (!password || !ssid || !sn || sn > 32 || !io || !io->ticks ||
      !io->cancel || !io->ticks_per_ms ||
      io->ticks_per_ms > UINT32_MAX / 30000u) {
    return WIFI_CREDENTIAL_ARGUMENT;
  }
  if (pn < 8 || pn > 63) {
    return WIFI_CREDENTIAL_PASSPHRASE;
  }
  for (size_t i = 0; i < pn; ++i) {
    if (password[i] < 32 || password[i] > 126) {
      return WIFI_CREDENTIAL_PASSPHRASE;
    }
  }
  char pass[64] = {0};
  memcpy(pass, password, pn);
  Derive d = {io, io->ticks(io->ctx), WIFI_CREDENTIAL_OK};
  // Upstream PBKDF2/HMAC; the SHA backend polls only for deadline/cancellation.
  // No altered rounds, derivation or success-shaped error fallback.
  ff_wpa_crypto_poll(progress, &d);
  if (progress(&d) && pbkdf2_sha1(pass, ssid, sn, 4096, out, 32) && !d.error) {
    d.error = WIFI_CREDENTIAL_CRYPTO;
  }
  ff_wpa_crypto_poll(NULL, NULL);
  if (!d.error) {
    (void)progress(&d);
  }
  wifi_secret_clear(pass, sizeof(pass));
  if (d.error) {
    wifi_secret_clear(out, 32);
  }
  return d.error;
}
