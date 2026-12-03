/* SPDX-License-Identifier: GPL-3.0-only */
#include "types.h"
#include "platform.h"
#include "crypto_entropy.h"
#include "mbedtls/platform.h"
#include "mbedtls/platform_util.h"
#if defined(__ARM9__)
#include "drivers/prng.h"
#else
#include "drivers/pxi.h"
#include "drivers/cache.h"
#include "ipc_arguments.h"
static alignas(32) uint32_t random_word[8];
#endif

bool crypto_native_read(void *context, unsigned lane, uint32_t *out) {
  (void)context;
  if (!out || lane > 1) {
    return false;
  }
#if defined(__ARM9__)
  *out = lane ? PRNG_GetRand1() : PRNG_GetRand0();
  return true;
#else
  uint32_t command = lane ? IPC_CMD9_PRNG_GET_RAND1 : IPC_CMD9_PRNG_GET_RAND0;
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_PRNG_GET_RAND0)] = {0};
  ipc_set_buffer(arguments, 0, random_word, sizeof(random_word));
  // Never interrupt an asynchronous filesystem owner to reseed the RNG.
  if (!PXI_beginCmd(command, arguments, FIRMFTP_IPC_WORDS(command))) {
    return false;
  }
  u32 result;
  while (!PXI_pollCmd(&result)) {
    // PXI_pollCmd enforces its independent terminal deadline.
  }
  if (!result) {
    *out = random_word[0];
  }
  mbedtls_platform_zeroize(random_word, sizeof(random_word));
  cleanDCacheRange(random_word, sizeof(random_word));
  return result == 0;
#endif
}

static uint32_t entropy_ticks(void *context) {
  (void)context;
  return platform_ticks();
}

static bool entropy_cancel(void *context) {
  (void)context;
  return false;
}

int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags,
                                 size_t *estimate_bits,
                                 unsigned char *output,
                                 size_t output_size) {
  *estimate_bits = 0;
  if (flags != PSA_DRIVER_GET_ENTROPY_FLAGS_NONE) {
    return PSA_ERROR_NOT_SUPPORTED;
  }
  const WifiEntropyIo io = {NULL,
                            crypto_native_read,
                            entropy_ticks,
                            entropy_cancel,
                            platform_ticks_per_ms()};
  WifiEntropyResult result;
  if (crypto_entropy_collect(&io, output, output_size, &result) !=
      WIFI_ENTROPY_OK) {
    return PSA_ERROR_INSUFFICIENT_ENTROPY;
  }
  // The platform trusts the console's random registers as its entropy source.
  // This declaration is not a measured entropy claim from the stuck check.
  // The upstream accumulator hashes these samples before seeding its DRBG.
  *estimate_bits = 8 * output_size;
  return PSA_SUCCESS;
}
