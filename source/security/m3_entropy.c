/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "m3_entropy.h"
#include "m3_auth.h"
#include "m2_radio.h"
#include "mbedtls/ctr_drbg.h"
#include <string.h>

typedef struct { uint8_t bytes[32]; bool used; } Seed;
static int entropy(void *ctx,unsigned char *out,size_t n)
{
    Seed *s=ctx;
    if(n!=sizeof(s->bytes) || s->used) return -1;
    memcpy(out,s->bytes,n); s->used=true; return 0;
}
M3EntropyError m3_entropy_nonce(const M3EntropyIo *io,uint8_t out[32],M3EntropyResult *r)
{
    if(out) m3_secret_clear(out,32);
    if(!r) return M3_ENTROPY_ARGUMENT;
    memset(r,0,sizeof(*r));
    if(!out || !io || !io->read || !io->ticks || !io->cancel || !io->ticks_per_ms ||
       io->ticks_per_ms>UINT32_MAX/2000u) return r->error=M3_ENTROPY_ARGUMENT;
    uint8_t raw[256]={0}; uint32_t previous[2]={0}; Seed seed={0};
    mbedtls_ctr_drbg_context drbg; mbedtls_ctr_drbg_init(&drbg);
    uint32_t start=io->ticks(io->ctx);
    for(unsigned i=0;i<64;++i) {
        if(io->cancel(io->ctx)) { r->error=M3_ENTROPY_CANCELLED; goto done; }
        if((uint32_t)(io->ticks(io->ctx)-start)>=2000u*io->ticks_per_ms) {
            r->error=M3_ENTROPY_TIMEOUT; goto done;
        }
        uint32_t word=0; unsigned lane=i&1u;
        if(!io->read(io->ctx,lane,&word)) {
            m3_secret_clear(&word,sizeof(word)); r->error=M3_ENTROPY_IO; goto done;
        }
        ++r->words;
        if(i>=2 && word==previous[lane]) {
            m3_secret_clear(&word,sizeof(word)); r->error=M3_ENTROPY_STUCK; goto done;
        }
        previous[lane]=word;
        for(unsigned j=0;j<4;++j) raw[4*i+j]=(uint8_t)(word>>(8*j));
        m3_secret_clear(&word,sizeof(word));
    }
    if(!m2_sha256(raw,sizeof(raw),seed.bytes)) { r->error=M3_ENTROPY_CRYPTO; goto done; }
    mbedtls_ctr_drbg_set_entropy_len(&drbg,sizeof(seed.bytes));
    static const unsigned char personal[]="firmftp 3ds snonce v1";
    if(mbedtls_ctr_drbg_set_nonce_len(&drbg,0) ||
       mbedtls_ctr_drbg_seed(&drbg,entropy,&seed,personal,sizeof(personal)-1) ||
       mbedtls_ctr_drbg_random(&drbg,out,32)) { r->error=M3_ENTROPY_CRYPTO; goto done; }
    if(io->cancel(io->ctx)) r->error=M3_ENTROPY_CANCELLED;
    else if((uint32_t)(io->ticks(io->ctx)-start)>=2000u*io->ticks_per_ms) r->error=M3_ENTROPY_TIMEOUT;
    else r->generated=true;
done:
    r->elapsed_ticks=io->ticks(io->ctx)-start;
    mbedtls_ctr_drbg_free(&drbg);
    m3_secret_clear(raw,sizeof(raw)); m3_secret_clear(previous,sizeof(previous));
    m3_secret_clear(&seed,sizeof(seed));
    if(r->error) m3_secret_clear(out,32);
    return r->error;
}
const char *m3_entropy_error_name(M3EntropyError e)
{
    static const char *const names[]={"OK","ARGUMENT","IPC_IO","CANCELLED","TIMEOUT","STUCK","CRYPTO"};
    return (unsigned)e<sizeof(names)/sizeof(*names) ? names[e]:"UNKNOWN";
}
