/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wifi_credentials.h"
#include "wifi_auth.h"
#include <string.h>
static bool nonzero(const uint8_t *p,size_t n)
{ unsigned v=0; for(size_t i=0;i<n;++i) v|=p[i]; return v!=0; }
bool wifi_authfile_valid(const uint8_t *p,size_t n,const WifiConfig *c)
{
    if(!p || n!=WIFI_AUTH_FILE_SIZE || !c || !c->ssid_length || c->ssid_length>32 ||
       memcmp(p,"FFM3AUTH",8) || p[8]!=1 || p[9]!=c->ssid_length || p[10]!=WIFI_NONCE_COUNT ||
       (p[11]!=WIFI_AUTH_PMK && p[11]!=WIFI_AUTH_PASSPHRASE) ||
       !nonzero(p+12,16) || memcmp(p+28,c->ssid,c->ssid_length) ||
       nonzero(p+28+c->ssid_length,32-c->ssid_length) ||
       (nonzero(p+60,32)!=(p[11]==WIFI_AUTH_PMK))) return false;
    uint8_t digest[32];
    bool valid=radio_sha256(p,n-32,digest) && wifi_equal(digest,p+n-32,32);
    wifi_secret_clear(digest,32); if(!valid) return false;
    for(unsigned i=0;i<WIFI_NONCE_COUNT;++i) {
        const uint8_t *nonce=p+92+32*i;
        if(!nonzero(nonce,32)) return false;
        for(unsigned j=0;j<i;++j) if(wifi_equal(nonce,p+92+32*j,32)) return false;
    }
    return true;
}
WifiCredentialError wifi_take_credentials(const uint8_t *p,size_t n,const WifiConfig *c,
                                     const uint8_t *psk,size_t pn,const WifiNonceIo *io,
                                     WifiAuthMaterial *out,WifiCredentialResult *r)
{
    if(out) wifi_secret_clear(out,sizeof(*out));
    if(!r) return WIFI_CREDENTIAL_ARGUMENT;
    memset(r,0,sizeof(*r)); r->slot=UINT8_MAX;
    if(!out || !io || !io->reserve || !io->ticks || !io->cancel || !io->ticks_per_ms ||
       io->ticks_per_ms>UINT32_MAX/20000) return r->error=WIFI_CREDENTIAL_ARGUMENT;
    if(!wifi_authfile_valid(p,n,c)) return r->error=WIFI_CREDENTIAL_FORMAT;
    size_t password_bytes=0;
    if(p[11]==WIFI_AUTH_PASSPHRASE) {
        if(!wifi_passphrase_length(psk,pn,&password_bytes)) return r->error=WIFI_CREDENTIAL_PASSPHRASE;
    } else if(psk || pn) return r->error=WIFI_CREDENTIAL_ARGUMENT;
    uint32_t start=io->ticks(io->ctx);
    for(unsigned i=0;i<WIFI_NONCE_COUNT;++i) {
        if(io->cancel(io->ctx)) return r->error=WIFI_CREDENTIAL_CANCELLED;
        if((uint32_t)(io->ticks(io->ctx)-start)>=5000*io->ticks_per_ms)
            return r->error=WIFI_CREDENTIAL_TIMEOUT;
        WifiReserveResult status=io->reserve(io->ctx,p+12,i);
        if(status==WIFI_ALREADY_USED) continue;
        if(status!=WIFI_RESERVED) return r->error=WIFI_CREDENTIAL_IO;
        r->slot=(uint8_t)i; r->reserved=true;
        /* Even cancellation after durable reservation consumes this nonce. */
        if(io->cancel(io->ctx)) return r->error=WIFI_CREDENTIAL_CANCELLED;
        if((uint32_t)(io->ticks(io->ctx)-start)>=5000*io->ticks_per_ms)
            return r->error=WIFI_CREDENTIAL_TIMEOUT;
        memcpy(out->nonce,p+92+32*i,32);
        if(p[11]==WIFI_AUTH_PASSPHRASE) {
            r->error=wifi_derive_pmk(psk,password_bytes,c->ssid,c->ssid_length,io,out->pmk);
            if(r->error) { wifi_secret_clear(out,sizeof(*out)); return r->error; }
            r->passphrase_derived=true;
        } else memcpy(out->pmk,p+60,32);
        return WIFI_CREDENTIAL_OK;
    }
    return r->error=WIFI_CREDENTIAL_EXHAUSTED;
}
WifiCredentialError wifi_take_nonce(const uint8_t *p,size_t n,const WifiConfig *c,const WifiNonceIo *io,
                               WifiAuthMaterial *out,WifiCredentialResult *r)
{ return wifi_take_credentials(p,n,c,NULL,0,io,out,r); }
const char *wifi_credential_error_name(WifiCredentialError e)
{
    static const char *const names[]={"OK","ARGUMENT","FORMAT","NONCES_EXHAUSTED","SD_IO","CANCELLED","TIMEOUT","PASSPHRASE_FORMAT","KEY_DERIVE","DEVICE_ENTROPY"};
    return (unsigned)e<sizeof(names)/sizeof(*names) ? names[e]:"UNKNOWN";
}

WifiCredentialError wifi_device_credentials(const uint8_t *p,size_t n,const WifiConfig *c,
                                       const uint8_t *psk,size_t pn,const WifiNonceIo *io,
                                       const WifiEntropyIo *entropy_io,WifiAuthMaterial *out,WifiCredentialResult *r)
{
    if(out) wifi_secret_clear(out,sizeof(*out));
    if(!r) return WIFI_CREDENTIAL_ARGUMENT;
    memset(r,0,sizeof(*r)); r->slot=UINT8_MAX;
    if(!out || !c || !c->ssid_length || c->ssid_length>32 || !io || !entropy_io)
        return r->error=WIFI_CREDENTIAL_ARGUMENT;
    bool derive=c->plaintext_credentials;
    if(derive) {
        if(p || n) return r->error=WIFI_CREDENTIAL_ARGUMENT;
    } else {
        if(!wifi_authfile_valid(p,n,c)) return r->error=WIFI_CREDENTIAL_FORMAT;
        derive=p[11]==WIFI_AUTH_PASSPHRASE;
    }
    if(derive&&!psk) return r->error=WIFI_CREDENTIAL_PASSPHRASE;
    if(!derive&&(psk||pn)) return r->error=WIFI_CREDENTIAL_ARGUMENT;
    return wifi_inline_credentials(c,derive?psk:NULL,derive?pn:0,
                                 derive?NULL:p+60,io,entropy_io,out,r);
}
WifiCredentialError wifi_inline_credentials(const WifiConfig *c,const uint8_t *psk,size_t pn,
                                       const uint8_t *pmk,const WifiNonceIo *io,
                                       const WifiEntropyIo *entropy_io,WifiAuthMaterial *out,WifiCredentialResult *r)
{
    if(out) wifi_secret_clear(out,sizeof(*out));
    if(!r) return WIFI_CREDENTIAL_ARGUMENT;
    memset(r,0,sizeof(*r));r->slot=UINT8_MAX;
    if(!out||!c||!c->ssid_length||c->ssid_length>32||!io||!entropy_io||
       (!!psk==!!pmk)||(!psk&&pn)) return r->error=WIFI_CREDENTIAL_ARGUMENT;
    bool derive=psk!=NULL;
    size_t password_bytes=0;
    if(derive) {
        if(!wifi_passphrase_length(psk,pn,&password_bytes)) return r->error=WIFI_CREDENTIAL_PASSPHRASE;
        r->error=wifi_derive_pmk(psk,password_bytes,c->ssid,c->ssid_length,io,out->pmk);
        if(r->error) goto failed;
        r->passphrase_derived=true;
    } else {
        if(psk || pn) return r->error=WIFI_CREDENTIAL_ARGUMENT;
        memcpy(out->pmk,pmk,32);
    }
    if(wifi_entropy_nonce(entropy_io,out->nonce,&r->entropy)) {
        r->error=WIFI_CREDENTIAL_ENTROPY; goto failed;
    }
    r->device_nonce=true;
    return WIFI_CREDENTIAL_OK;
failed:
    wifi_secret_clear(out,sizeof(*out));
    return r->error;
}
