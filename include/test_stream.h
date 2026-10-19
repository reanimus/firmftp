/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "tinycrypt/sha256.h"
#define TEST_STREAM_BLOCK 4096u
#define TEST_STREAM_HEADER 48u
#define TEST_STREAM_MIN_MS 600000u
#define TEST_STREAM_MAX_BYTES (1024u*1024u*1024u)
#define TEST_STREAM_MAX_BLOCKS 262144u /* Bounds wire-byte counters even for 1-byte blocks. */
typedef enum { TEST_STREAM_OK, TEST_STREAM_HEADER_ERROR, TEST_STREAM_SEQUENCE,
    TEST_STREAM_LENGTH, TEST_STREAM_PATTERN, TEST_STREAM_HASH, TEST_STREAM_EARLY,
    TEST_STREAM_CRYPTO, TEST_STREAM_EXTRA } TestStreamError;
typedef struct {
    TestStreamError error;
    uint32_t blocks,bytes,started,minimum_ms,elapsed_ms;
    bool started_valid,done;
    uint8_t digest[32]; /* Public deterministic stream, never received arbitrary bytes. */
} TestStreamResult;
typedef struct {
    TestStreamResult result;
    uint8_t header[TEST_STREAM_HEADER],reply[TEST_STREAM_HEADER],block[TEST_STREAM_BLOCK];
    uint32_t header_used,block_used,wanted,output_at,output_size;
    bool final;
    struct tc_sha256_state_struct total;
} TestStream;
/* One application owner, no I/O/heap. feed returns bytes consumed; zero means
 * output backpressure/error/done. peek borrows until queued/feed/clear. queued
 * means copied by transport, not TCP acknowledged. All lengths <=4096/48. */
void test_stream_init(TestStream *,uint32_t minimum_ms);
size_t test_stream_feed(TestStream *,const uint8_t *,size_t,uint32_t now_ms);
const uint8_t *test_stream_peek(const TestStream *,size_t *);
bool test_stream_queued(TestStream *,size_t);
void test_stream_clear(TestStream *); /* Retains only result, clears work/data. */
uint8_t test_stream_pattern(uint32_t sequence,uint32_t offset);
const char *test_stream_error_name(TestStreamError);
