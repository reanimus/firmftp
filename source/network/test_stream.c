/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "test_stream.h"
#include <string.h>

static uint32_t get32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t v) {
  for (unsigned i = 0; i < 4; ++i) {
    p[i] = (uint8_t)(v >> (8 * i));
  }
}

uint8_t test_stream_pattern(uint32_t sequence, uint32_t offset) {
  return (uint8_t)(((offset * 73u + 19u) ^ (sequence * 29u) ^ (offset >> 8)) &
                   255u);
}

void test_stream_clear(TestStream *stream) {
  if (!stream) {
    return;
  }
  TestStreamResult r = stream->result;
  memset(stream, 0, sizeof(*stream));
  stream->result = r;
}

void test_stream_init(TestStream *stream, uint32_t minimum_ms) {
  memset(stream, 0, sizeof(*stream));
  stream->result.minimum_ms = minimum_ms;
  if (minimum_ms > TEST_STREAM_MIN_MS || !tc_sha256_init(&stream->total)) {
    stream->result.error = TEST_STREAM_CRYPTO;
    return;
  }
  memcpy(stream->reply, "FFM3RDY1", 8);
  put32(stream->reply + 8, TEST_STREAM_BLOCK);
  put32(stream->reply + 12, minimum_ms);
  stream->output_size = 16;
}

static void error(TestStream *stream, TestStreamError e) {
  stream->result.error = e;
  test_stream_clear(stream);
}

static void response(TestStream *stream,
                     const char magic[8],
                     uint32_t seq,
                     uint32_t size,
                     const uint8_t hash[32]) {
  memcpy(stream->reply, magic, 8);
  put32(stream->reply + 8, seq);
  put32(stream->reply + 12, size);
  memcpy(stream->reply + 16, hash, 32);
  stream->output_at = 0;
  stream->output_size = TEST_STREAM_HEADER + (stream->final ? 0 : size);
}

static void header(TestStream *stream, uint32_t now) {
  TestStreamResult *stream_result = &stream->result;
  if (get32(stream->header + 8) != stream_result->blocks) {
    error(stream, TEST_STREAM_SEQUENCE);
    return;
  }
  uint32_t n = get32(stream->header + 12);
  if (!memcmp(stream->header, "FFM3END1", 8)) {
    if (n != stream_result->bytes || !stream_result->blocks) {
      error(stream, TEST_STREAM_LENGTH);
      return;
    }
    stream_result->elapsed_ms = now - stream_result->started;
    if (stream_result->elapsed_ms < stream_result->minimum_ms) {
      error(stream, TEST_STREAM_EARLY);
      return;
    }
    struct tc_sha256_state_struct copy = stream->total;
    if (!tc_sha256_final(stream_result->digest, &copy)) {
      error(stream, TEST_STREAM_CRYPTO);
      return;
    }
    if (memcmp(stream_result->digest, stream->header + 16, 32)) {
      memset(stream_result->digest, 0, 32);
      error(stream, TEST_STREAM_HASH);
      return;
    }
    stream->final = true;
    response(stream,
             "FFM3DONE",
             stream_result->blocks,
             stream_result->bytes,
             stream_result->digest);
    return;
  }
  if (memcmp(stream->header, "FFM3BLK1", 8)) {
    error(stream, TEST_STREAM_HEADER_ERROR);
    return;
  }
  if (!n || n > TEST_STREAM_BLOCK ||
      stream_result->blocks >= TEST_STREAM_MAX_BLOCKS ||
      n > TEST_STREAM_MAX_BYTES - stream_result->bytes) {
    error(stream, TEST_STREAM_LENGTH);
    return;
  }
  stream->wanted = n;
  if (!stream_result->started_valid) {
    stream_result->started = now;
    stream_result->started_valid = true;
  }
}

static void block(TestStream *stream) {
  TestStreamResult *stream_result = &stream->result;
  uint8_t hash[32];
  struct tc_sha256_state_struct state;
  for (uint32_t i = 0; i < stream->wanted; ++i) {
    if (stream->block[i] != test_stream_pattern(stream_result->blocks, i)) {
      error(stream, TEST_STREAM_PATTERN);
      return;
    }
  }
  if (!tc_sha256_init(&state) ||
      !tc_sha256_update(&state, stream->block, stream->wanted) ||
      !tc_sha256_final(hash, &state) ||
      !tc_sha256_update(&stream->total, stream->block, stream->wanted)) {
    error(stream, TEST_STREAM_CRYPTO);
    return;
  }
  if (memcmp(hash, stream->header + 16, 32)) {
    error(stream, TEST_STREAM_HASH);
    return;
  }
  response(stream, "FFM3ACK1", stream_result->blocks, stream->wanted, hash);
  ++stream_result->blocks;
  stream_result->bytes += stream->wanted;
}

size_t test_stream_feed(TestStream *stream,
                        const uint8_t *p,
                        size_t n,
                        uint32_t now) {
  if (!stream || (!p && n) || stream->result.error) {
    return 0;
  }
  if (stream->result.done) {
    if (n) {
      error(stream, TEST_STREAM_EXTRA);
    }
    return 0;
  }
  if (stream->output_at < stream->output_size) {
    return 0;
  }
  size_t used = 0;
  if (stream->header_used < TEST_STREAM_HEADER) {
    size_t take = TEST_STREAM_HEADER - stream->header_used;
    if (take > n) {
      take = n;
    }
    if (take) {
      memcpy(stream->header + stream->header_used, p, take);
    }
    stream->header_used += (uint32_t)take;
    used += take;
    if (stream->header_used == TEST_STREAM_HEADER) {
      header(stream, now);
    }
  }
  if (stream->wanted && !stream->result.error && !stream->output_size) {
    size_t take = stream->wanted - stream->block_used;
    if (take > n - used) {
      take = n - used;
    }
    if (take) {
      memcpy(stream->block + stream->block_used, p + used, take);
    }
    stream->block_used += (uint32_t)take;
    used += take;
    if (stream->block_used == stream->wanted) {
      block(stream);
    }
  }
  return used;
}

const uint8_t *test_stream_peek(const TestStream *stream, size_t *n) {
  if (!n) {
    return NULL;
  }
  *n = 0;
  if (!stream || stream->result.error ||
      stream->output_at >= stream->output_size) {
    return NULL;
  }
  uint32_t head = stream->output_size == 16 ? 16 : TEST_STREAM_HEADER;
  if (stream->output_at < head) {
    *n = head - stream->output_at;
    return stream->reply + stream->output_at;
  }
  *n = stream->output_size - stream->output_at;
  return stream->block + (stream->output_at - head);
}

bool test_stream_queued(TestStream *stream, size_t n) {
  size_t available;
  if (!test_stream_peek(stream, &available) || !n || n > available) {
    return false;
  }
  stream->output_at += (uint32_t)n;
  if (stream->output_at == stream->output_size) {
    if (stream->final) {
      stream->result.done = true;
    }
    stream->output_at = stream->output_size = stream->header_used =
        stream->block_used = stream->wanted = 0;
    memset(stream->header, 0, sizeof(stream->header));
    memset(stream->block, 0, sizeof(stream->block));
  }
  return true;
}

const char *test_stream_error_name(TestStreamError e) {
  static const char *const n[] = {"OK",
                                  "HEADER",
                                  "SEQUENCE",
                                  "LENGTH",
                                  "PATTERN",
                                  "HASH",
                                  "TOO_SHORT",
                                  "CRYPTO",
                                  "EXTRA"};
  return (unsigned)e < sizeof(n) / sizeof(*n) ? n[e] : "UNKNOWN";
}
