/* SPDX-License-Identifier: GPL-3.0-only */
#include "types.h"
#include "fs.h"
#include "platform.h"
#include "wifi_auth.h"
#include "wifi_credentials.h"
#include "crypto_entropy.h"
#include <string.h>

typedef struct {
  bool (*cancel)(void);
} Context;

static uint32_t ticks(void *ctx) {
  (void)ctx;
  return platform_ticks();
}

static bool cancelled(void *ctx) {
  Context *c = ctx;
  return c->cancel && c->cancel();
}

WifiCredentialError wifi_load_credentials_native(
    const WifiConfig *config,
    const uint8_t *psk,
    size_t pn,
    const uint8_t *pmk,
    const uint8_t *wep_key,
    WifiAuthMaterial *out,
    WifiCredentialResult *credential_result,
    bool (*cancel)(void)) {
  Context c = {cancel};
  const WifiCredentialIo io = {&c, ticks, cancelled, platform_ticks_per_ms()};
  const WifiEntropyIo entropy_io = {
      &c, crypto_native_read, ticks, cancelled, platform_ticks_per_ms()};
  return wifi_inline_credentials(
      config, psk, pn, pmk, wep_key, &io, &entropy_io, out, credential_result);
}
