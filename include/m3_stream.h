/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "tinycrypt/sha256.h"
#define M3_STREAM_BLOCK 4096u
#define M3_STREAM_HEADER 48u
#define M3_STREAM_MIN_MS 600000u
#define M3_STREAM_MAX_BYTES (1024u*1024u*1024u)
#define M3_STREAM_MAX_BLOCKS 262144u /* Bounds wire-byte counters even for 1-byte blocks. */
typedef enum { M3_STREAM_OK, M3_STREAM_HEADER_ERROR, M3_STREAM_SEQUENCE,
    M3_STREAM_LENGTH, M3_STREAM_PATTERN, M3_STREAM_HASH, M3_STREAM_EARLY,
    M3_STREAM_CRYPTO, M3_STREAM_EXTRA } M3StreamError;
typedef struct {
    M3StreamError error;
    uint32_t blocks,bytes,started,minimum_ms,elapsed_ms;
    bool started_valid,done;
    uint8_t digest[32]; /* Public deterministic stream, never received arbitrary bytes. */
} M3StreamResult;
typedef struct {
    M3StreamResult result;
    uint8_t header[M3_STREAM_HEADER],reply[M3_STREAM_HEADER],block[M3_STREAM_BLOCK];
    uint32_t header_used,block_used,wanted,output_at,output_size;
    bool final;
    struct tc_sha256_state_struct total;
} M3Stream;
/* One application owner, no I/O/heap. feed returns bytes consumed; zero means
 * output backpressure/error/done. peek borrows until queued/feed/clear. queued
 * means copied by transport, not TCP acknowledged. All lengths <=4096/48. */
void m3_stream_init(M3Stream *,uint32_t minimum_ms);
size_t m3_stream_feed(M3Stream *,const uint8_t *,size_t,uint32_t now_ms);
const uint8_t *m3_stream_peek(const M3Stream *,size_t *);
bool m3_stream_queued(M3Stream *,size_t);
void m3_stream_clear(M3Stream *); /* Retains only result, clears work/data. */
uint8_t m3_stream_pattern(uint32_t sequence,uint32_t offset);
const char *m3_stream_error_name(M3StreamError);
