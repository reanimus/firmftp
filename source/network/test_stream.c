/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "test_stream.h"
#include <string.h>
static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static void put32(uint8_t *p,uint32_t v)
{ for(unsigned i=0;i<4;++i) p[i]=(uint8_t)(v>>(8*i)); }
uint8_t test_stream_pattern(uint32_t sequence,uint32_t offset)
{ return (uint8_t)(((offset*73u+19u)^(sequence*29u)^(offset>>8))&255u); }
void test_stream_clear(TestStream *s)
{
    if(!s) return;
    TestStreamResult r=s->result; memset(s,0,sizeof(*s)); s->result=r;
}
void test_stream_init(TestStream *s,uint32_t minimum_ms)
{
    memset(s,0,sizeof(*s)); s->result.minimum_ms=minimum_ms;
    if(minimum_ms>TEST_STREAM_MIN_MS || !tc_sha256_init(&s->total)) { s->result.error=TEST_STREAM_CRYPTO; return; }
    memcpy(s->reply,"FFM3RDY1",8); put32(s->reply+8,TEST_STREAM_BLOCK); put32(s->reply+12,minimum_ms);
    s->output_size=16;
}
static void error(TestStream *s,TestStreamError e)
{ s->result.error=e; test_stream_clear(s); }
static void response(TestStream *s,const char magic[8],uint32_t seq,uint32_t size,const uint8_t hash[32])
{
    memcpy(s->reply,magic,8); put32(s->reply+8,seq); put32(s->reply+12,size);
    memcpy(s->reply+16,hash,32); s->output_at=0;
    s->output_size=TEST_STREAM_HEADER+(s->final ? 0:size);
}
static void header(TestStream *s,uint32_t now)
{
    TestStreamResult *r=&s->result;
    if(get32(s->header+8)!=r->blocks) { error(s,TEST_STREAM_SEQUENCE); return; }
    uint32_t n=get32(s->header+12);
    if(!memcmp(s->header,"FFM3END1",8)) {
        if(n!=r->bytes || !r->blocks) { error(s,TEST_STREAM_LENGTH); return; }
        r->elapsed_ms=now-r->started;
        if(r->elapsed_ms<r->minimum_ms) { error(s,TEST_STREAM_EARLY); return; }
        struct tc_sha256_state_struct copy=s->total;
        if(!tc_sha256_final(r->digest,&copy)) { error(s,TEST_STREAM_CRYPTO); return; }
        if(memcmp(r->digest,s->header+16,32)) { memset(r->digest,0,32); error(s,TEST_STREAM_HASH); return; }
        s->final=true; response(s,"FFM3DONE",r->blocks,r->bytes,r->digest); return;
    }
    if(memcmp(s->header,"FFM3BLK1",8)) { error(s,TEST_STREAM_HEADER_ERROR); return; }
    if(!n || n>TEST_STREAM_BLOCK || r->blocks>=TEST_STREAM_MAX_BLOCKS || n>TEST_STREAM_MAX_BYTES-r->bytes) { error(s,TEST_STREAM_LENGTH); return; }
    s->wanted=n;
    if(!r->started_valid) { r->started=now; r->started_valid=true; }
}
static void block(TestStream *s)
{
    TestStreamResult *r=&s->result; uint8_t hash[32]; struct tc_sha256_state_struct state;
    for(uint32_t i=0;i<s->wanted;++i)
        if(s->block[i]!=test_stream_pattern(r->blocks,i)) { error(s,TEST_STREAM_PATTERN); return; }
    if(!tc_sha256_init(&state) || !tc_sha256_update(&state,s->block,s->wanted) ||
       !tc_sha256_final(hash,&state) || !tc_sha256_update(&s->total,s->block,s->wanted)) {
        error(s,TEST_STREAM_CRYPTO); return;
    }
    if(memcmp(hash,s->header+16,32)) { error(s,TEST_STREAM_HASH); return; }
    response(s,"FFM3ACK1",r->blocks,s->wanted,hash); ++r->blocks; r->bytes+=s->wanted;
}
size_t test_stream_feed(TestStream *s,const uint8_t *p,size_t n,uint32_t now)
{
    if(!s || (!p && n) || s->result.error) return 0;
    if(s->result.done) { if(n) error(s,TEST_STREAM_EXTRA); return 0; }
    if(s->output_at<s->output_size) return 0;
    size_t used=0;
    if(s->header_used<TEST_STREAM_HEADER) {
        size_t take=TEST_STREAM_HEADER-s->header_used; if(take>n) take=n;
        if(take) memcpy(s->header+s->header_used,p,take);
        s->header_used+=(uint32_t)take; used+=take;
        if(s->header_used==TEST_STREAM_HEADER) header(s,now);
    }
    if(s->wanted && !s->result.error && !s->output_size) {
        size_t take=s->wanted-s->block_used; if(take>n-used) take=n-used;
        if(take) memcpy(s->block+s->block_used,p+used,take);
        s->block_used+=(uint32_t)take; used+=take;
        if(s->block_used==s->wanted) block(s);
    }
    return used;
}
const uint8_t *test_stream_peek(const TestStream *s,size_t *n)
{
    if(!n) return NULL;
    *n=0; if(!s || s->result.error || s->output_at>=s->output_size) return NULL;
    uint32_t head=s->output_size==16 ? 16:TEST_STREAM_HEADER;
    if(s->output_at<head) { *n=head-s->output_at; return s->reply+s->output_at; }
    *n=s->output_size-s->output_at; return s->block+(s->output_at-head);
}
bool test_stream_queued(TestStream *s,size_t n)
{
    size_t available; if(!test_stream_peek(s,&available) || !n || n>available) return false;
    s->output_at+=(uint32_t)n;
    if(s->output_at==s->output_size) {
        if(s->final) s->result.done=true;
        s->output_at=s->output_size=s->header_used=s->block_used=s->wanted=0;
        memset(s->header,0,sizeof(s->header)); memset(s->block,0,sizeof(s->block));
    }
    return true;
}
const char *test_stream_error_name(TestStreamError e)
{
    static const char *const n[]={"OK","HEADER","SEQUENCE","LENGTH","PATTERN","HASH","TOO_SHORT","CRYPTO","EXTRA"};
    return (unsigned)e<sizeof(n)/sizeof(*n) ? n[e]:"UNKNOWN";
}
