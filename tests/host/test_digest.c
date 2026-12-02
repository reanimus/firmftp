/* SPDX-License-Identifier: GPL-3.0-only */
#include "digest.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void erased(const Sha256Context *context) {
  const unsigned char *bytes = (const unsigned char *)context;
  for (size_t i = 0; i < sizeof(*context); ++i) {
    assert(bytes[i] == 0);
  }
}

static void matches(const uint8_t digest[32], const char *hex) {
  static const char digits[] = "0123456789abcdef";
  for (unsigned i = 0; i < 32; ++i) {
    assert(hex[i * 2] == digits[digest[i] >> 4]);
    assert(hex[i * 2 + 1] == digits[digest[i] & 15]);
  }
}

int main(void) {
  uint8_t digest[32], snapshot[32];
  assert(sha256_hash("", 0, digest));
  matches(digest,
          "e3b0c44298fc1c149afbf4c8996fb92427ae"
          "41e4649b934ca495991b7852b855");
  assert(sha256_hash("abc", 3, digest));
  matches(digest,
          "ba7816bf8f01cfea414140de5dae2223b0"
          "0361a396177a9cb410ff61f20015ad");
  Sha256Context context;
  assert(sha256_start(&context));
  assert(sha256_update(&context, "abc", 3));
  assert(sha256_snapshot(snapshot, &context));
  assert(!memcmp(snapshot, digest, 32) && context.active);
  assert(sha256_update(&context, "", 0));
  assert(sha256_update(&context, "def", 3));
  assert(sha256_finish(digest, &context));
  matches(digest,
          "bef57ec7f53a6d40beb640a780a639c8"
          "3bc29ac8a9816f1fc6c5c6dcd93c4721f");
  erased(&context);

  // Independently generated SHA-256 digests of the deterministic pattern.
  static const struct {
    size_t bytes;
    const char *expected;
  } boundaries[] = {
      {55, "0c43a30970ee9525a6603d5656803c325bded148fa65bbd363df54cb3ac3dee5"},
      {56, "f4dcdc09c846d1b3621701516b300055c1e7875e216ba019dd4423f5a420f2d0"},
      {63, "ba3bb62c4369fe74e7b94392d0f04ed284a7b5d7295bfa48fabdb25c01d85ab7"},
      {64, "cb6862268ca7c02e7b6af558f0e3d236ce9ec7ff41cc746b2848c04c582da94e"},
      {65, "b68af55df9ce8ee60870e45d10e36b2e8363c9896f6e62478dcb6f593a4d7133"},
      {127, "a8365b6e6ed1daf56c41bae89ab089c03b671240ae103070480a7f271bdbad57"},
      {128, "d399f065c9f21e2fd51e2aeadb7768eab7e6e45e5150f31227c9711934a4d1d3"},
      {129, "d672408e0571636ea21092304eb31ba8fc1fbffc5d5ea6531d62b072714599db"},
  };
  uint8_t pattern[129];
  for (unsigned i = 0; i < sizeof(pattern); ++i) {
    pattern[i] = (uint8_t)(i * 73 + 19);
  }
  for (unsigned i = 0; i < sizeof(boundaries) / sizeof(boundaries[0]); ++i) {
    assert(sha256_start(&context));
    for (size_t offset = 0; offset < boundaries[i].bytes; ++offset) {
      assert(sha256_update(&context, pattern + offset, 1));
    }
    assert(sha256_snapshot(digest, &context));
    matches(digest, boundaries[i].expected);
    assert(sha256_finish(digest, &context));
    matches(digest, boundaries[i].expected);
    erased(&context);
  }

  // Standard million-'a' vector exercises many block compressions and a final
  // partial block. Varying update boundaries must not affect the digest.
  unsigned char block[257];
  memset(block, 'a', sizeof(block));
  assert(sha256_start(&context));
  for (size_t left = 1000000; left;) {
    size_t count = left < sizeof(block) ? left : sizeof(block);
    assert(sha256_update(&context, block, count));
    left -= count;
  }
  assert(sha256_finish(digest, &context));
  matches(digest,
          "cdc76e5c9914fb9281a1c7e284d73e67"
          "f1809a48a497200e046d39ccc7112cd0");
  erased(&context);

  // Independent boundary vectors are also checked by existing SAVE, firmware
  // and diagnostic-stream fixtures. Check poisoned-state cleanup explicitly.
  assert(sha256_start(&context));
  assert(sha256_update(&context, block, 55));
  assert(!sha256_update(&context, NULL, 0));
  erased(&context);
  assert(!sha256_finish(digest, &context));
  assert(!memcmp(digest, (uint8_t[32]){0}, 32));
  assert(!sha256_snapshot(digest, &context));
  assert(sha256_start(&context));
  assert(!sha256_finish(NULL, &context));
  erased(&context);
  assert(!sha256_start(NULL));
  assert(!sha256_update(NULL, block, 1));
  assert(!sha256_hash(NULL, 1, digest));
  assert(!sha256_hash(block, 1, NULL));
  sha256_clear(NULL);
  puts(
      "SHA-256: independent vectors, streaming/snapshot and failure erasure "
      "PASS");
}
