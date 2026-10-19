/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "radio.h"
#include <string.h>

/* BMI/HTC/SDIO protocol facts: pinned Calico and Android3DS sources in
 * docs/M2-RADIO.md. Never use this as a general target memory interface. */
static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0]|(uint16_t)p[1]<<8); }
static uint32_t u32(const uint8_t *p) { return u16(p)|(uint32_t)u16(p+2)<<16; }
static void put16(uint8_t *p,uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static void put32(uint8_t *p,uint32_t v) { put16(p,(uint16_t)v); put16(p+2,(uint16_t)(v>>16)); }
static uint32_t ticks(RadioTransport *d) { return d->link->ticks(d->link->ctx); }
static bool expired(RadioTransport *d,uint32_t start,uint32_t ms)
{ return (uint32_t)(ticks(d)-start)>=ms*d->link->ticks_per_ms; }
static RadioError service(RadioTransport *d)
{
    if((!d->service_active||d->service_ms)&&
       expired(d,d->service_active?d->service_start:d->started,
               d->service_active?d->service_ms:RADIO_SESSION_MS)) return RADIO_SESSION_TIMEOUT;
    return d->link->cancel(d->link->ctx) ? RADIO_CANCELLED:RADIO_OK;
}
static void stage(RadioTransport *d,RadioStage s)
{
    d->result.stage=s; d->result.stage_ticks[s]=ticks(d)-d->started;
    if(d->stage_changed) d->stage_changed(s);
}
#define TRY(expr) do { RadioError e_=(expr); if(e_) return e_; } while(0)
static RadioError transfer(RadioTransport *d,bool write,uint32_t addr,uint8_t *buf,size_t n)
{
    TRY(service(d));
    SdioError e=d->link->transfer(d->link->ctx,write,addr,buf,n);
    return e==SDIO_OK ? RADIO_OK:(e==SDIO_CANCELLED ? RADIO_CANCELLED:RADIO_IO);
}
static RadioError diag(RadioTransport *d,bool write,uint32_t addr,uint32_t *value)
{
    uint8_t address[4],data[4]; put32(address,addr);
    if(write) { put32(data,*value); TRY(transfer(d,true,0x474,data,4)); }
    uint32_t reg=write ? 0x478:0x47c;
    TRY(transfer(d,true,reg+1,address+1,3));
    TRY(transfer(d,true,reg,address,1)); /* Low byte triggers one operation. */
    if(!write) { TRY(transfer(d,false,0x474,data,4)); *value=u32(data); }
    return RADIO_OK;
}
static bool ram_range(const RadioProfile *p,uint32_t address,size_t size)
{ return address>=p->ram_start && address<=p->ram_end && size<=p->ram_end-address; }
static RadioError bmi_send(RadioTransport *d,size_t size)
{
    uint8_t count[4]; uint32_t start=ticks(d);
    if(size<4 || size>256 || size%4) return RADIO_ARGUMENT;
    d->result.bmi_last_command=u32(d->tx);
    for(;;) {
        TRY(transfer(d,false,0x450,count,4)); /* Low-byte read decrements ONCE. */
        if(count[0]) break;
        if(expired(d,start,1000)) return RADIO_BMI_CREDIT_TIMEOUT;
    }
    TRY(transfer(d,true,0x1000u-(uint32_t)size,d->tx,size));
    ++d->result.bmi_commands;
    return RADIO_OK;
}
static RadioError bmi_receive(RadioTransport *d,uint8_t *p,size_t size,uint32_t timeout)
{
    uint8_t valid[4]; uint32_t start=ticks(d);
    if(size<4 || size>128 || size%4) return RADIO_ARGUMENT;
    for(;;) {
        TRY(transfer(d,false,0x405,valid,4));
        if(valid[0]&1u) break;
        if(expired(d,start,timeout)) return RADIO_BMI_RESPONSE_TIMEOUT;
    }
    return transfer(d,false,0x1000u-(uint32_t)size,p,size);
}
static RadioError bmi_target(RadioTransport *d)
{
    put32(d->tx,8); TRY(bmi_send(d,4)); TRY(bmi_receive(d,d->rx,4,1000));
    d->result.bmi_version=u32(d->rx);
    if(d->result.bmi_version!=UINT32_MAX) return RADIO_UNSUPPORTED;
    TRY(bmi_receive(d,d->rx,4,1000));
    if(u32(d->rx)!=12) return RADIO_BMI_FORMAT;
    TRY(bmi_receive(d,d->rx,8,1000));
    d->result.bmi_version=u32(d->rx); d->result.bmi_type=u32(d->rx+4);
    return d->result.bmi_version==d->profile->bmi_version &&
           d->result.bmi_type==d->profile->bmi_type ? RADIO_OK:RADIO_UNSUPPORTED;
}
static RadioError bmi_word(RadioTransport *d,uint32_t addr,uint32_t value)
{
    if(!ram_range(d->profile,addr,4) || addr%4) return RADIO_TARGET_RANGE;
    put32(d->tx,3); put32(d->tx+4,addr); put32(d->tx+8,4); put32(d->tx+12,value);
    return bmi_send(d,16);
}
static RadioError bmi_soc(RadioTransport *d,bool write,uint32_t address,uint32_t *value)
{
    /* Only the four documented volatile clock/sleep registers of this profile. */
    if(address!=0x180c0 && address!=0x40c4 && address!=0x4028 && address!=0x4020)
        return RADIO_TARGET_RANGE;
    put32(d->tx,write ? 7:6); put32(d->tx+4,address);
    if(write) put32(d->tx+8,*value);
    TRY(bmi_send(d,write ? 12:8));
    if(!write) { TRY(bmi_receive(d,d->rx,4,1000)); *value=u32(d->rx); }
    return RADIO_OK;
}
static RadioError bmi_blob(RadioTransport *d,const uint8_t *p,size_t n,uint32_t address,bool lz)
{
    if(!p || !n || n>43000) return RADIO_ARGUMENT;
    size_t padded=(n+3u)&~3u;
    if(!ram_range(d->profile,address,padded) || address%4) return RADIO_TARGET_RANGE;
    if(lz) { put32(d->tx,13); put32(d->tx+4,address); TRY(bmi_send(d,8)); }
    for(size_t at=0;at<padded;) {
        /* 244-byte chunks leave room for the largest (WRITE_MEMORY) header. */
        size_t chunk=padded-at; if(chunk>244) chunk=244;
        size_t header=lz ? 8:12;
        memset(d->tx,0,header+chunk); put32(d->tx,lz ? 14:3);
        if(lz) put32(d->tx+4,(uint32_t)chunk);
        else { put32(d->tx+4,address+(uint32_t)at); put32(d->tx+8,(uint32_t)chunk); }
        size_t original=chunk; if(original>n-at) original=n-at;
        memcpy(d->tx+header,p+at,original);
        TRY(bmi_send(d,header+chunk));
        d->result.upload_bytes+=(uint32_t)original; at+=chunk;
    }
    if(lz) { put32(d->tx,13); put32(d->tx+4,0); TRY(bmi_send(d,8)); }
    return RADIO_OK;
}
static RadioError bootstrap(RadioTransport *d,const RadioFirmware *f)
{
    const RadioProfile *p=d->profile; RadioResult *r=&d->result; uint32_t value;
    stage(d,RADIO_COLD_STATE);
    TRY(diag(d,false,p->hi+0x58,&r->board_before));
    if(r->board_before) return RADIO_NOT_COLD; /* No speculative warm soft reset. */
    stage(d,RADIO_TARGET_INFO); TRY(bmi_target(d));
    stage(d,RADIO_CLOCKS); TRY(bmi_word(d,p->hi,2));
    TRY(bmi_soc(d,false,0x180c0,&value)); value|=8; TRY(bmi_soc(d,true,0x180c0,&value));
    TRY(bmi_soc(d,false,0x40c4,&value)); value|=1; TRY(bmi_soc(d,true,0x40c4,&value));
    value=5; TRY(bmi_soc(d,true,0x4028,&value));
    value=0; TRY(bmi_soc(d,true,0x4020,&value));
    stage(d,RADIO_HELPER_LOAD);
    TRY(bmi_blob(d,f->data[3],f->size[3],p->main_load,false));
    TRY(bmi_blob(d,f->data[2],f->size[2],p->helper_load,false));
    stage(d,RADIO_HELPER_EXECUTE);
    put32(d->tx,4); put32(d->tx+4,p->helper_execute); put32(d->tx+8,p->helper_parameter);
    TRY(bmi_send(d,12)); TRY(bmi_receive(d,d->rx,4,5000)); r->helper_result=u32(d->rx);
    stage(d,RADIO_MAIN_LOAD); TRY(bmi_blob(d,f->data[1],f->size[1],p->main_load,true));
    TRY(bmi_blob(d,f->data[3],f->size[3],p->main_load,false));
    stage(d,RADIO_DATASET_LOAD); TRY(bmi_blob(d,f->data[0],f->size[0],p->dataset_load,false));
    TRY(bmi_word(d,p->hi+0x18,p->dataset_load));
    TRY(bmi_word(d,p->hi+0x6c,128)); TRY(bmi_word(d,p->hi+0x74,0x63));
    stage(d,RADIO_BMI_HANDOFF); put32(d->tx,1); TRY(bmi_send(d,4));
    stage(d,RADIO_BOARD_READY); uint32_t start=ticks(d);
    for(;;) {
        TRY(diag(d,false,p->hi+0x58,&r->board_after));
        if(r->board_after==1) break;
        if(r->board_after) return RADIO_BOARD_INVALID;
        if(expired(d,start,3000)) return RADIO_BOARD_TIMEOUT;
    }
    TRY(diag(d,false,p->hi+0x54,&r->board_pointer));
    if(!ram_range(p,r->board_pointer,0x300) || r->board_pointer%4) return RADIO_BOARD_INVALID;
    /* Read only the board version/type word: no calibration/MAC dump. The
       native helper/ROM reads real EEPROM; this host never supplies board data. */
    TRY(diag(d,false,r->board_pointer+0x10,&value));
    if((value>>24)!=0x60) return RADIO_BOARD_INVALID;
    return RADIO_OK;
}
static RadioError mailbox(RadioTransport *d,bool write,uint8_t *p,size_t bytes)
{
    size_t padded=(bytes+127u)&~127u;
    if(!bytes || padded>RADIO_PACKET_MAX) return RADIO_HTC_FORMAT;
    if(write) memset(p+bytes,0,padded-bytes);
    for(size_t at=0;at<padded;) {
        size_t n=padded-at; if(n>512) n=512;
        TRY(transfer(d,write,0x1000u-(uint32_t)padded+(uint32_t)at,p+at,n)); at+=n;
    }
    if(write) ++d->result.tx_packets; else ++d->result.rx_packets;
    return RADIO_OK;
}
static RadioError receive(RadioTransport *d,uint32_t timeout,uint8_t *ep,const uint8_t **p,size_t *n)
{
    uint32_t look=d->lookahead, start=ticks(d); d->lookahead=0;
    RadioHtcDiagnostic *h=&d->result.htc;
    memset(h,0,sizeof(*h)); h->check=RADIO_HTC_CHECK_LOOKAHEAD;
    while(!look) {
        uint8_t regs[16]; TRY(transfer(d,false,0x400,regs,sizeof(regs)));
        RadioResult *r=&d->result;
        r->host_status=regs[0]; r->cpu_status=regs[1]; r->error_status=regs[2];
        r->count_status=regs[3]; r->lookahead_valid=regs[5];
        /* Fail safely on target assertion or FIFO error. Never dump crash RAM. */
        if(regs[1] || regs[2] || (regs[3]&1u)) return RADIO_TARGET_ERROR;
        if(regs[5]&1u) {
            look=u32(regs+8);
            if(!look) return RADIO_HTC_FORMAT;
        }
        if(!look && expired(d,start,timeout)) return RADIO_HTC_TIMEOUT;
    }
    h->lookahead=look;
    size_t size=6u+(look>>16);
    if(size>RADIO_PACKET_MAX || (look&255u)>=RADIO_ENDPOINTS) return RADIO_HTC_FORMAT;
    TRY(mailbox(d,false,d->rx,size));
    h->header=u32(d->rx); h->header_valid=true;
    h->control[0]=d->rx[4]; h->control[1]=d->rx[5];
    h->check=RADIO_HTC_CHECK_LOOKAHEAD_MATCH;
    if(u32(d->rx)!=look) return RADIO_HTC_FORMAT;
    return radio_decode_htc(d,d->rx,size,ep,p,n);
}
static RadioError decode_observed(RadioTransport *d,const uint8_t *p,size_t n)
{
    /* Late beacons/completion from the previous scan cannot satisfy this one.
     * Disconnect/key-delete responses are handled before a new scan is sent. */
    if(d->recovering&&n>=2&&(u16(p)==0x1004||u16(p)==0x100a)&&
       (d->result.stage!=RADIO_PASSIVE_SCAN||d->result.scan_done)) return RADIO_OK;
    RadioError e=radio_decode_wmi(d,p,n);
    if(!e && d->observe) d->observe(d->observe_ctx,p,n);
    return e;
}
static RadioError wait_frame(RadioTransport *d,uint8_t ep,const uint8_t *p,size_t n)
{
    if(ep==d->result.control_endpoint) return decode_observed(d,p,n);
    if(d->recovering&&ep&&ep<RADIO_ENDPOINTS&&d->result.endpoints[ep].service>=0x101&&
       d->result.endpoints[ep].service<=0x104) {++d->recovery_discarded;return RADIO_OK;}
    return RADIO_HTC_FORMAT;
}
static RadioError send(RadioTransport *d,uint8_t ep,const uint8_t *p,size_t n)
{
    RadioResult *r=&d->result;
    if(n>RADIO_PACKET_MAX-6 || ep>=RADIO_ENDPOINTS) return RADIO_ARGUMENT;
    unsigned credits=0;
    if(ep) {
        if(!r->endpoints[ep].service || n>r->endpoints[ep].max_message || !r->credit_size)
            return RADIO_HTC_SERVICE;
        credits=(unsigned)(n+6+r->credit_size-1)/r->credit_size;
        uint32_t start=ticks(d);
        while(r->credit_available<credits) {
            if(expired(d,start,1000)) return RADIO_HTC_CREDITS;
            uint8_t from; const uint8_t *body; size_t length;
            RadioError e=receive(d,1000,&from,&body,&length);
            if(e) return e==RADIO_HTC_TIMEOUT ? RADIO_HTC_CREDITS:e;
            if(length) {
                TRY(wait_frame(d,from,body,length));
            }
        }
    }
    /* p may refer to tx+6, so prepare payload before clearing only the header. */
    memmove(d->tx+6,p,n); memset(d->tx,0,6);
    d->tx[0]=ep; d->tx[1]=ep ? 1:0; put16(d->tx+2,(uint16_t)n);
    TRY(mailbox(d,true,d->tx,n+6));
    if(ep) { r->credit_available-=(uint16_t)credits; r->endpoints[ep].debt+=(uint16_t)credits; }
    return RADIO_OK;
}
static RadioError htc(RadioTransport *d)
{
    RadioResult *r=&d->result; uint8_t ep; const uint8_t *body; size_t n;
    /* Only mailbox 0 is used. Byte-mode SDIO remains at the validated identification clock.
       Set the card's function-1 block size to match HTC's 128-byte padding. */
    uint8_t v=128;
    if(d->link->direct(d->link->ctx,true,0x110,&v)) return RADIO_IO;
    v=0; if(d->link->direct(d->link->ctx,true,0x111,&v)) return RADIO_IO;
    if(d->link->direct(d->link->ctx,false,0x110,&v) || v!=128) return RADIO_IO;
    if(d->link->direct(d->link->ctx,false,0x111,&v) || v) return RADIO_IO;
    stage(d,RADIO_HTC_READY); TRY(receive(d,3000,&ep,&body,&n));
    RadioHtcDiagnostic *h=&r->htc;
    /* Inspect only the documented READY fields, after framing and ID checks.
       Even an unexpected length must remain diagnosable without a body dump. */
    if(!ep && n>=2) { h->control_id=u16(body); h->control_valid=true; }
    if(h->control_valid && h->control_id==1 && n>=8) {
        h->ready_credits=u16(body+2); h->ready_credit_size=u16(body+4);
        h->ready_endpoints=body[6]; h->ready_valid=true;
    }
    h->check=RADIO_HTC_CHECK_READY_ENDPOINT; if(ep) return RADIO_HTC_FORMAT;
    h->check=RADIO_HTC_CHECK_READY_LENGTH; if(n!=8) return RADIO_HTC_FORMAT;
    h->check=RADIO_HTC_CHECK_READY_ID; if(u16(body)!=1) return RADIO_HTC_FORMAT;
    h->check=RADIO_HTC_CHECK_READY_CREDITS;
    if(!u16(body+2) || u16(body+2)>255) return RADIO_HTC_FORMAT;
    h->check=RADIO_HTC_CHECK_READY_CREDIT_SIZE;
    if(!u16(body+4) || u16(body+4)>RADIO_PACKET_MAX) return RADIO_HTC_FORMAT;
    h->check=RADIO_HTC_CHECK_READY_ENDPOINTS;
    /* READY advertises target capacity, not a required host table size.
       M2-002 observed 22; we use only five services and bound each assignment
       separately, like the pinned donor's HTCConnectService/ENDPOINT_MAX check. */
    if(body[6]<6) return RADIO_HTC_FORMAT;
    h->check=RADIO_HTC_CHECK_NONE;
    r->credit_total=r->credit_available=u16(body+2); r->credit_size=u16(body+4);
    r->max_endpoints=body[6]; r->htc_ready=true;
    stage(d,RADIO_HTC_CONNECT);
    for(uint16_t id=0x100;id<=0x104;++id) {
        uint8_t cmd[8]={2,0}; put16(cmd+2,id); put16(cmd+4,id==0x100 ? 0:5);
        TRY(send(d,0,cmd,sizeof(cmd))); TRY(receive(d,1000,&ep,&body,&n));
        h->check=RADIO_HTC_CHECK_SERVICE;
        if(!ep && n>=2) { h->control_id=u16(body); h->control_valid=true; }
        if(!ep && n>=10 && u16(body)==3) {
            h->service_id=u16(body+2); h->service_status=body[4]; h->service_endpoint=body[5];
            h->service_max_message=u16(body+6); h->service_valid=true;
        }
        if(ep || n<10 || u16(body)!=3 || u16(body+2)!=id || n!=10u+body[8]) return RADIO_HTC_FORMAT;
        uint8_t assigned=body[5]; uint16_t max=u16(body+6);
        if(body[4] || !assigned || assigned>=RADIO_ENDPOINTS || assigned>=r->max_endpoints ||
           !max || max>RADIO_PACKET_MAX-6 ||
           r->endpoints[assigned].service) return RADIO_HTC_SERVICE;
        r->endpoints[assigned]=(RadioEndpoint){id,max,0};
        if(id==0x100) r->control_endpoint=assigned;
        h->check=RADIO_HTC_CHECK_NONE;
    }
    stage(d,RADIO_HTC_SETUP); const uint8_t done[2]={4,0}; return send(d,0,done,2);
}
static RadioError wmi_send(RadioTransport *d,uint16_t command,const uint8_t *p,size_t n)
{
    if(n>128) return RADIO_ARGUMENT;
    uint8_t message[130]; put16(message,command);
    if(n) memcpy(message+2,p,n);
    RadioError error=send(d,d->result.control_endpoint,message,n+2);
    /* Operational key commands may carry private material. PIO has completed
     * on return; no queued/DMA user owns either copy. Do not retain stack or
     * mailbox copies, including when the transport fails. */
    volatile uint8_t *wipe=message;
    for(size_t i=0;i<sizeof(message);++i) wipe[i]=0;
    wipe=d->tx;
    for(size_t i=0;i<sizeof(d->tx);++i) wipe[i]=0;
    return error;
}
static RadioError wmi_wait(RadioTransport *d,const bool *done,uint32_t timeout,RadioError timed_out)
{
    uint32_t start=ticks(d);
    while(!*done) {
        if(expired(d,start,timeout)) return timed_out;
        uint8_t ep; const uint8_t *p; size_t n;
        /* 100 ms slices preserve overall deadline even during credit-only RX. */
        RadioError e=receive(d,100,&ep,&p,&n);
        if(e==RADIO_HTC_TIMEOUT) continue;
        if(e) return e;
        if(n) {
            TRY(wait_frame(d,ep,p,n));
        }
    }
    return RADIO_OK;
}
static RadioError passive_scan(RadioTransport *d)
{
    RadioResult *r=&d->result;
    uint8_t params[20]={0};
    put16(params,0xffff); put16(params+2,0xffff); put16(params+4,0xffff);
    put16(params+8,200); params[10]=3; params[11]=0x10;
    TRY(wmi_send(d,8,params,sizeof(params)));
    uint8_t filter[8]={1,0,0,0,0,0,0,0}; TRY(wmi_send(d,9,filter,sizeof(filter)));
    uint8_t start[18+2*RADIO_CHANNELS]={0}; put32(start,1); start[17]=r->channel_count;
    for(unsigned i=0;i<r->channel_count;++i) put16(start+18+2*i,r->channels[i]);
    stage(d,RADIO_PASSIVE_SCAN); TRY(wmi_send(d,7,start,18u+2u*r->channel_count));
    TRY(wmi_wait(d,&r->scan_done,12000,RADIO_SCAN_TIMEOUT));
    stage(d,RADIO_SCAN_COMPLETE);
    if(!r->ap_count) return RADIO_NO_NETWORKS;
    if(!d->config->ssid_length) return RADIO_AP_UNCONFIGURED;
    return r->target_count ? RADIO_OK:RADIO_AP_NOT_FOUND;
}
static RadioError scan(RadioTransport *d)
{
    RadioResult *r=&d->result; const RadioProfile *profile=d->profile;
    stage(d,RADIO_WMI_READY); TRY(wmi_wait(d,&r->wmi_ready,3000,RADIO_WMI_TIMEOUT));
    uint32_t app; TRY(diag(d,false,profile->hi,&app));
    /* Xtensa cached RAM alias -> physical RAM. Accept exactly either mapping. */
    if(app>=0x900000 && app<0xa00000) app-=0x400000;
    if(app%4 || !ram_range(profile,app,4) || app<profile->hi+0x100 ||
       (app>=r->board_pointer && app<r->board_pointer+0x300)) return RADIO_TARGET_RANGE;
    uint32_t protocol=2; TRY(diag(d,true,app,&protocol));
    uint8_t zero[4]={0}; TRY(wmi_send(d,0x47,zero,4)); /* Type4 heartbeat timeout off. */
    stage(d,RADIO_CHANNEL_QUERY); TRY(wmi_send(d,0x0e,NULL,0));
    TRY(wmi_wait(d,&r->channels_ready,2000,RADIO_WMI_TIMEOUT));
    /* Firmware-owned allowed-channel list only; no regulatory or TX-power
       overrides. Passive means no probe SSID and ACTIVE_SCAN flag clear.
       200 ms passive dwell is a bounded experiment, not a compatibility fact. */
    return passive_scan(d);
}
static RadioError rescan(RadioTransport *d)
{
    /* Pinned WMI_DISCONNECT_CMDID=3, DELETE_CIPHER_KEY_CMDID=0x17,
     * WMI_DELETE_CIPHER_KEY_CMD={u8 keyIndex}, maximum index3. No persistent
     * device writes. FIFO control ordering puts all deletes before scanning.
     * Source/protocol provenance and hardware uncertainty: REFERENCES.md. */
    TRY(wmi_send(d,3,NULL,0));
    for(uint8_t key=0;key<4;++key) TRY(wmi_send(d,0x17,&key,1));
    /* Association narrowed the channel mask. Restore only firmware-provided
     * permitted channels, using the existing 2.4 GHz PHY tuple. */
    uint8_t channels[4+2*RADIO_CHANNELS]={0,0,2,0};channels[3]=d->result.channel_count;
    for(unsigned i=0;i<d->result.channel_count;++i) put16(channels+4+2*i,d->result.channels[i]);
    TRY(wmi_send(d,0x11,channels,4u+2u*d->result.channel_count));
    /* Consume already queued events/data before opening the scan window. This
     * preserves credit reports without feeding old traffic to a new IP/auth
     * owner. A continuously busy queue is a bounded transport failure. */
    uint32_t start=ticks(d);
    for(;;) {
        if(expired(d,start,1000)) return RADIO_HTC_TIMEOUT;
        uint8_t ep;const uint8_t *p;size_t n;
        RadioError e=receive(d,1,&ep,&p,&n);
        if(e==RADIO_HTC_TIMEOUT) break;
        if(e) return e;
        if(n) TRY(wait_frame(d,ep,p,n));
    }
    return passive_scan(d);
}
RadioError radio_rescan(RadioTransport *d,const WifiConfig *config,
                  void (*observe)(void *,const uint8_t *,size_t),void *ctx)
{
    if(!d||!d->link||!config||!config->ssid_length||config->ssid_length>32||
       !d->service_active||!d->result.wmi_ready||!d->result.channels_ready||
       !d->result.channel_count||d->result.channel_count>RADIO_CHANNELS||
       (d->result.error!=RADIO_OK&&d->result.error!=RADIO_NO_NETWORKS&&d->result.error!=RADIO_AP_NOT_FOUND)) return RADIO_ARGUMENT;
    d->config=config;d->observe=observe;d->observe_ctx=ctx;d->recovering=true;
    d->result.stage=RADIO_SCAN_COMPLETE;d->result.scan_done=false;d->result.scan_status=0;
    d->result.ap_count=d->result.target_count=0;d->result.bss_events=d->result.ap_overflow=0;
    memset(d->result.aps,0,sizeof(d->result.aps));
    RadioError e=rescan(d);d->recovering=false;return d->result.error=e;
}
RadioError radio_run(RadioTransport *d,const SdioLink *link,const SdioResult *id,const RadioProfile *p,
               const RadioFirmware *f,const WifiConfig *config,void (*notify)(RadioStage))
{ return radio_run_observed(d,link,id,p,f,config,notify,NULL,NULL); }
RadioError radio_run_observed(RadioTransport *d,const SdioLink *link,const SdioResult *id,const RadioProfile *p,
               const RadioFirmware *f,const WifiConfig *config,void (*notify)(RadioStage),
               void (*observe)(void *,const uint8_t *,size_t),void *ctx)
{
    if(!d) return RADIO_ARGUMENT;
    memset(d,0,sizeof(*d));
    if(!link || !link->transfer || !link->direct || !link->ticks || !link->cancel ||
       !link->ticks_per_ms || link->ticks_per_ms>UINT32_MAX/(2u*RADIO_SESSION_MS) ||
       !p || !id || !config || config->ssid_length>32) return d->result.error=RADIO_ARGUMENT;
    d->link=link; d->profile=p; d->config=config; d->stage_changed=notify; d->started=ticks(d);
    d->observe=observe; d->observe_ctx=ctx;
    stage(d,RADIO_VALIDATE);
    RadioError e=radio_verify_firmware(p,f,&d->result.verified_blobs);
    if(!e && (!id->identity_valid || !id->chip_id_valid || id->vendor!=p->vendor ||
              id->device!=p->device || id->chip_id!=p->chip_id)) e=RADIO_UNSUPPORTED;
    if(!e && (p->dataset_load<=p->main_load ||
       !radio_lz_size(f->data[1],f->size[1],p->dataset_load-p->main_load,&d->result.expanded_bytes)))
        e=RADIO_FIRMWARE_FORMAT;
    if(!e) e=bootstrap(d,f);
    if(!e) e=htc(d);
    if(!e) e=scan(d);
    d->result.elapsed_ticks=ticks(d)-d->started;
    return d->result.error=e; /* Caller always resets/quiesces through SDIO. */
}
RadioError radio_control_try(RadioTransport *d,uint16_t command,const uint8_t *p,size_t n)
{
    if(!d || !d->link || n>128 || (n && !p) || !d->result.wmi_ready ||
       !d->result.credit_size) return RADIO_ARGUMENT;
    unsigned needed=(unsigned)(n+8+d->result.credit_size-1)/d->result.credit_size;
    if(d->result.credit_available<needed) return RADIO_HTC_CREDITS;
    return wmi_send(d,command,p,n);
}
bool radio_begin_service(RadioTransport *d,uint32_t ms)
{
    if(!d || !d->link || !d->link->begin_service || ms>SDIO_SERVICE_MAX_MS ||
       d->link->ticks_per_ms>UINT32_MAX/(2u*SDIO_SERVICE_MAX_MS) || d->service_active ||
       (d->result.error!=RADIO_OK&&d->result.error!=RADIO_NO_NETWORKS&&d->result.error!=RADIO_AP_NOT_FOUND) || d->result.stage!=RADIO_SCAN_COMPLETE || !d->result.scan_done ||
       !d->result.wmi_ready || !d->result.channels_ready || !d->result.channel_count || service(d)!=RADIO_OK) return false;
    if(!d->link->begin_service(d->link->ctx,ms)) return false;
    d->service_start=ticks(d); d->service_ms=ms; d->service_active=true; return true;
}
RadioError radio_receive(RadioTransport *d,uint32_t timeout,uint8_t *ep,const uint8_t **p,size_t *n)
{
    if(!d || !d->link || !ep || !p || !n || !timeout || timeout>1000)
        return RADIO_ARGUMENT;
    return receive(d,timeout,ep,p,n);
}
RadioError radio_data_try(RadioTransport *d,uint8_t ep,const uint8_t *p,size_t n)
{
    if(!d || !d->link || !p || (n<24 && !(n==2 && p[0]==0 && p[1]==2)) || n>1536 || !ep || ep>=RADIO_ENDPOINTS ||
       !d->result.wmi_ready || !d->result.credit_size) return RADIO_ARGUMENT;
    const RadioEndpoint *endpoint=&d->result.endpoints[ep];
    if(endpoint->service<0x101 || endpoint->service>0x104 || n>endpoint->max_message)
        return RADIO_HTC_SERVICE;
    unsigned needed=(unsigned)(n+6+d->result.credit_size-1)/d->result.credit_size;
    if(d->result.credit_available<needed) return RADIO_HTC_CREDITS;
    return send(d,ep,p,n);
}
const char *radio_error_name(RadioError e)
{
    static const char *const names[]={"OK","ARGUMENT","UNSUPPORTED","FW_SIZE","FW_HASH","FW_FORMAT",
        "CANCELLED","SESSION_TIMEOUT","SDIO_IO","NOT_COLD","BMI_CREDIT_TIMEOUT","BMI_RESPONSE_TIMEOUT",
        "BMI_FORMAT","TARGET_RANGE","BOARD_TIMEOUT","BOARD_INVALID","HTC_TIMEOUT","HTC_FORMAT",
        "HTC_SERVICE","HTC_CREDITS","WMI_TIMEOUT","WMI_FORMAT","WMI_COMMAND_ERROR","TARGET_ERROR",
        "CHANNEL_LIST","SCAN_TIMEOUT","SCAN_FAILED","NO_NETWORKS","AP_NOT_FOUND","AP_UNCONFIGURED"};
    return (unsigned)e<sizeof(names)/sizeof(*names) ? names[e]:"UNKNOWN";
}
const char *radio_stage_name(RadioStage s)
{
    static const char *const names[]={"FW VALIDATE","COLD STATE","BMI TARGET INFO","RADIO CLOCKS",
        "HELPER LOAD","HELPER EXECUTE","MAIN FW LOAD","DATASET LOAD","BMI HANDOFF","BOARD READY",
        "HTC READY WAIT","HTC CONNECT","HTC SETUP","WMI READY WAIT","CHANNEL QUERY","PASSIVE SCAN","SCAN COMPLETE"};
    return (unsigned)s<RADIO_STAGE_COUNT ? names[s]:"UNKNOWN";
}
const char *radio_htc_check_name(RadioHtcCheck check)
{
    static const char *const names[]={"NONE","LOOKAHEAD","LOOKAHEAD_MATCH","HEADER","ENDPOINT",
        "TRAILER","CREDIT_REPORT","READY_ENDPOINT","READY_LENGTH","READY_ID","READY_CREDITS",
        "READY_CREDIT_SIZE","READY_ENDPOINTS","SERVICE"};
    return (unsigned)check<sizeof(names)/sizeof(*names) ? names[check]:"UNKNOWN";
}
const char *radio_channel_check_name(RadioChannelCheck check)
{
    static const char *const names[]={"NONE","STATE","HEADER","COUNT","LENGTH","FREQUENCY","DUPLICATE"};
    return (unsigned)check<sizeof(names)/sizeof(*names) ? names[check]:"UNKNOWN";
}
