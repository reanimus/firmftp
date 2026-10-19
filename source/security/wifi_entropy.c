/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wifi_entropy.h"
#include "wifi_auth.h"
#include "radio.h"
#include "mbedtls/ctr_drbg.h"
#include <string.h>

typedef struct { uint8_t bytes[32]; bool used; } Seed;
static int entropy(void *ctx,unsigned char *out,size_t n)
{
    Seed *s=ctx;
    if(n!=sizeof(s->bytes) || s->used) return -1;
    memcpy(out,s->bytes,n); s->used=true; return 0;
}
WifiEntropyError wifi_entropy_nonce(const WifiEntropyIo *io,uint8_t out[32],WifiEntropyResult *r)
{
    if(out) wifi_secret_clear(out,32);
    if(!r) return WIFI_ENTROPY_ARGUMENT;
    memset(r,0,sizeof(*r));
    if(!out || !io || !io->read || !io->ticks || !io->cancel || !io->ticks_per_ms ||
       io->ticks_per_ms>UINT32_MAX/2000u) return r->error=WIFI_ENTROPY_ARGUMENT;
    uint8_t raw[256]={0}; uint32_t previous[2]={0}; Seed seed={0};
    mbedtls_ctr_drbg_context drbg; mbedtls_ctr_drbg_init(&drbg);
    uint32_t start=io->ticks(io->ctx);
    for(unsigned i=0;i<64;++i) {
        if(io->cancel(io->ctx)) { r->error=WIFI_ENTROPY_CANCELLED; goto done; }
        if((uint32_t)(io->ticks(io->ctx)-start)>=2000u*io->ticks_per_ms) {
            r->error=WIFI_ENTROPY_TIMEOUT; goto done;
        }
        uint32_t word=0; unsigned lane=i&1u;
        if(!io->read(io->ctx,lane,&word)) {
            wifi_secret_clear(&word,sizeof(word)); r->error=WIFI_ENTROPY_IO; goto done;
        }
        ++r->words;
        if(i>=2 && word==previous[lane]) {
            wifi_secret_clear(&word,sizeof(word)); r->error=WIFI_ENTROPY_STUCK; goto done;
        }
        previous[lane]=word;
        for(unsigned j=0;j<4;++j) raw[4*i+j]=(uint8_t)(word>>(8*j));
        wifi_secret_clear(&word,sizeof(word));
    }
    if(!radio_sha256(raw,sizeof(raw),seed.bytes)) { r->error=WIFI_ENTROPY_CRYPTO; goto done; }
    mbedtls_ctr_drbg_set_entropy_len(&drbg,sizeof(seed.bytes));
    static const unsigned char personal[]="firmftp 3ds snonce v1";
    if(mbedtls_ctr_drbg_set_nonce_len(&drbg,0) ||
       mbedtls_ctr_drbg_seed(&drbg,entropy,&seed,personal,sizeof(personal)-1) ||
       mbedtls_ctr_drbg_random(&drbg,out,32)) { r->error=WIFI_ENTROPY_CRYPTO; goto done; }
    if(io->cancel(io->ctx)) r->error=WIFI_ENTROPY_CANCELLED;
    else if((uint32_t)(io->ticks(io->ctx)-start)>=2000u*io->ticks_per_ms) r->error=WIFI_ENTROPY_TIMEOUT;
    else r->generated=true;
done:
    r->elapsed_ticks=io->ticks(io->ctx)-start;
    mbedtls_ctr_drbg_free(&drbg);
    wifi_secret_clear(raw,sizeof(raw)); wifi_secret_clear(previous,sizeof(previous));
    wifi_secret_clear(&seed,sizeof(seed));
    if(r->error) wifi_secret_clear(out,32);
    return r->error;
}
const char *wifi_entropy_error_name(WifiEntropyError e)
{
    static const char *const names[]={"OK","ARGUMENT","IPC_IO","CANCELLED","TIMEOUT","STUCK","CRYPTO"};
    return (unsigned)e<sizeof(names)/sizeof(*names) ? names[e]:"UNKNOWN";
}
