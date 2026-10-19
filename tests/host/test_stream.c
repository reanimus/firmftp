/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "test_stream.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static void put(uint8_t *p, uint32_t v) {
  for (unsigned i = 0; i < 4; ++i) {
    p[i] = (uint8_t)(v >> (8 * i));
  }
}

static void hash(const uint8_t *p, size_t n, uint8_t out[32]) {
  struct tc_sha256_state_struct s;
  assert(tc_sha256_init(&s) && tc_sha256_update(&s, p, n) &&
         tc_sha256_final(out, &s));
}

static size_t drain(TestStream *s, uint8_t *out) {
  size_t n, used = 0;
  const uint8_t *p;
  while ((p = test_stream_peek(s, &n))) {
    if (n > 13) {
      n = 13;
    }
    if (out) {
      memcpy(out + used, p, n);
    }
    assert(test_stream_queued(s, n));
    used += n;
  }
  return used;
}

static void init(TestStream *s, uint32_t ms) {
  uint8_t out[16];
  test_stream_init(s, ms);
  assert(drain(s, out) == 16 && !memcmp(out, "FFM3RDY1", 8));
}

static size_t request(uint8_t *p, unsigned seq, unsigned n) {
  memcpy(p, "FFM3BLK1", 8);
  put(p + 8, seq);
  put(p + 12, n);
  for (unsigned i = 0; i < n; ++i) {
    p[48 + i] = test_stream_pattern(seq, i);
  }
  hash(p + 48, n, p + 16);
  return 48 + n;
}

static void feed(
    TestStream *s, const uint8_t *p, size_t n, unsigned chunk, uint32_t now) {
  while (n && !s->result.error) {
    size_t take = n > chunk ? chunk : n,
           used = test_stream_feed(s, p, take, now);
    assert(used && used <= take);
    p += used;
    n -= used;
  }
}

static void valid(void) {
  TestStream s;
  uint8_t p[4144], out[4144], digest[32];
  uint32_t start = UINT32_MAX - 100;
  for (unsigned chunk = 1; chunk < 80; ++chunk) {
    init(&s, 600000);
    size_t n = request(p, 0, 4096);
    feed(&s, p, n, chunk, start);
    assert(!s.result.error && s.result.bytes == 4096 && s.result.blocks == 1);
    assert(!test_stream_feed(
        &s, p, n, start)); /* Backpressure cannot consume next command. */
    assert(drain(&s, out) == n && !memcmp(out, "FFM3ACK1", 8) &&
           !memcmp(out + 8, p + 8, n - 8));
    hash(p + 48, 4096, digest);
    memcpy(p, "FFM3END1", 8);
    put(p + 8, 1);
    put(p + 12, 4096);
    memcpy(p + 16, digest, 32);
    feed(&s, p, 48, chunk, start + 600001);
    assert(!s.result.error && s.result.elapsed_ms == 600001);
    assert(!s.result.done);
    assert(drain(&s, out) == 48 && s.result.done &&
           !memcmp(out, "FFM3DONE", 8));
    assert(!memcmp(s.result.digest, digest, 32));
    assert(!test_stream_feed(&s, p, 1, 0) &&
           s.result.error == TEST_STREAM_EXTRA);
    test_stream_clear(&s);
    for (unsigned j = 0; j < sizeof(s.block); ++j) {
      assert(!s.block[j]);
    }
  }
  // Multiple nonaligned/one-byte blocks share the aggregate hash.
  init(&s, 0);
  struct tc_sha256_state_struct total;
  assert(tc_sha256_init(&total));
  unsigned sizes[] = {1, 513, 4096, 7}, bytes = 0;
  for (unsigned i = 0; i < 4; ++i) {
    size_t n = request(p, i, sizes[i]);
    tc_sha256_update(&total, p + 48, sizes[i]);
    bytes += sizes[i];
    feed(&s, p, n, 43, i);
    assert(drain(&s, NULL) == n);
  }
  tc_sha256_final(digest, &total);
  memcpy(p, "FFM3END1", 8);
  put(p + 8, 4);
  put(p + 12, bytes);
  memcpy(p + 16, digest, 32);
  feed(&s, p, 48, 48, 10);
  assert(drain(&s, out) == 48 && s.result.done && s.result.bytes == bytes);
}

static void invalid(void) {
  TestStream s;
  uint8_t p[4144];
  for (unsigned mode = 0; mode < 7; ++mode) {
    init(&s, 600000);
    size_t n = request(p, 0, 513);
    TestStreamError want[] = {TEST_STREAM_HEADER_ERROR,
                              TEST_STREAM_SEQUENCE,
                              TEST_STREAM_LENGTH,
                              TEST_STREAM_LENGTH,
                              TEST_STREAM_HASH,
                              TEST_STREAM_PATTERN,
                              TEST_STREAM_LENGTH};
    if (mode == 0) {
      p[0] = 0;
    }
    if (mode == 1) {
      p[8] = 1;
    }
    if (mode == 2) {
      put(p + 12, 0);
    }
    if (mode == 3) {
      put(p + 12, 4097);
    }
    if (mode == 4) {
      p[16] ^= 1;
    }
    if (mode == 5) {
      p[48] ^= 1;
    }
    if (mode == 6) {
      s.result.bytes = TEST_STREAM_MAX_BYTES - 512;
    }
    feed(&s, p, n, 17, 1);
    assert(s.result.error == want[mode]);
    size_t out;
    assert(!test_stream_peek(&s, &out) && !out &&
           !test_stream_feed(&s, p, n, 1));
  }
  init(&s, 600000);
  size_t n = request(p, 0, 1);
  feed(&s, p, n, 49, 10);
  drain(&s, NULL);
  memcpy(p, "FFM3END1", 8);
  put(p + 8, 1);
  put(p + 12, 1); /* Per-block == total hash. */
  feed(&s, p, 48, 48, 600009);
  assert(s.result.error == TEST_STREAM_EARLY);
  init(&s, 0);
  s.result.blocks = TEST_STREAM_MAX_BLOCKS;
  n = request(p, TEST_STREAM_MAX_BLOCKS, 1);
  feed(&s, p, n, 49, 10);
  assert(s.result.error == TEST_STREAM_LENGTH);
  // Every truncated size retains incomplete input, never reports done.
  n = request(p, 0, 4096);
  for (size_t i = 0; i < n; ++i) {
    init(&s, 0);
    assert(test_stream_feed(&s, p, i, 0) == i);
    assert(!s.result.done && !s.result.error && !s.result.blocks);
  }
  unsigned seed = 17;
  for (unsigned i = 0; i < 20000; ++i) {
    init(&s, 0);
    seed = seed * 1664525 + 1013904223;
    size_t size = seed % sizeof(p);
    for (size_t j = 0; j < size; ++j) {
      seed = seed * 1664525 + 1013904223;
      p[j] = (uint8_t)(seed >> 24);
    }
    (void)test_stream_feed(&s, p, size, seed);
    drain(&s, NULL);
    assert(!s.result.done && s.result.bytes <= 4096);
  }
}

int main(void) {
  valid();
  invalid();
  puts(
      "Memory test stream: fragmentation, backpressure, SHA-256, clock wrap, "
      "bounds, truncation and 20000 malformed messages passed");
}
