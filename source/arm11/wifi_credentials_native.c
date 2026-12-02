/* SPDX-License-Identifier: GPL-3.0-only */
#include "types.h"
#include "fs.h"
#include "platform.h"
#include "wifi_auth.h"
#include "wifi_credentials.h"
#include "drivers/pxi.h"
#include "drivers/cache.h"
#include "ipc_arguments.h"
#include <string.h>

// Static cache-line-separated PXI buffers; one synchronous ARM11 caller.
static alignas(32) uint32_t random_word[8];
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

static bool read_random(void *ctx, unsigned lane, uint32_t *out) {
  (void)ctx;
  if (lane > 1) {
    return false;
  }
  // Existing ARM9 getters read only 10011000/10011010. PXI handles both
  // caches and has independent bounded waits with a terminal fault on loss.
  // Dedicated full cache line avoids sharing private caller stack contents.
  memset(random_word, 0, sizeof(random_word));
  uint32_t command = lane ? IPC_CMD9_PRNG_GET_RAND1 : IPC_CMD9_PRNG_GET_RAND0;
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_PRNG_GET_RAND0)] = {0};
  ipc_set_buffer(arguments, 0, random_word, sizeof(random_word));
  u32 result = PXI_sendCmd(command, arguments, FIRMFTP_IPC_WORDS(command));
  if (!result) {
    *out = random_word[0];
  }
  wifi_secret_clear(random_word, sizeof(random_word));
  cleanDCacheRange(random_word, sizeof(random_word));
  return result == 0;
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
      &c, read_random, ticks, cancelled, platform_ticks_per_ms()};
  return wifi_inline_credentials(
      config, psk, pn, pmk, wep_key, &io, &entropy_io, out, credential_result);
}
