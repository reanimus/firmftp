/* SPDX-License-Identifier: GPL-3.0-only */
#include "types.h"
#include "digest.h"
#include "crypto_entropy.h"
#include "psa/crypto_extra.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint32_t clock_ticks;
static uint32_t clock_step;
static unsigned reads;
static bool stuck;

uint32_t platform_ticks(void) {
  clock_ticks += clock_step;
  return clock_ticks;
}

uint32_t platform_ticks_per_ms(void) {
  return 1;
}

static u32 random_lane(unsigned lane) {
  assert(lane == (reads & 1));
  ++reads;
  return stuck ? 0 : reads * 73 + 19;
}

u32 PRNG_GetRand0(void) {
  return random_lane(0);
}

u32 PRNG_GetRand1(void) {
  return random_lane(1);
}

int main(void) {
  uint8_t digest[32];
  stuck = true;
  assert(!sha256_hash("abc", 3, digest));
  assert(!memcmp(digest, (uint8_t[32]){0}, sizeof(digest)));
  assert(reads == 3);
  reads = 0;
  stuck = false;
  clock_step = 1000;
  assert(!sha256_hash("abc", 3, digest));
  assert(!memcmp(digest, (uint8_t[32]){0}, sizeof(digest)));
  clock_step = 0;
  reads = 0;
  assert(sha256_hash("abc", 3, digest));
  assert(reads >= 32);
  const uint8_t expected[32] = {0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea,
                                0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
                                0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c,
                                0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad};
  assert(!memcmp(digest, expected, sizeof(digest)));
  unsigned before = reads;
  assert(sha256_hash("abc", 3, digest) && reads == before);
  uint8_t random[32];
  assert(psa_generate_random(random, sizeof(random)) == PSA_SUCCESS);
  assert(reads == before);  // Shared generator remains seeded between hashes.
  mbedtls_psa_crypto_free();
  puts(
      "ARM9 PSA: actual native entropy adapter, stuck/deadline/retry and "
      "SHA-256 PASS");
}
