/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "radio.h"
#include <string.h>
static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0]|(uint16_t)p[1]<<8); }
static uint32_t u32(const uint8_t *p) { return u16(p)|(uint32_t)u16(p+2)<<16; }

RadioError radio_decode_htc(RadioTransport *d,const uint8_t *p,size_t n,uint8_t *ep,
                     const uint8_t **payload,size_t *length)
{
    if(!d || !p || !ep || !payload || !length) return RADIO_ARGUMENT;
    RadioResult *r=&d->result;
    r->htc.check=RADIO_HTC_CHECK_HEADER;
    if(n<6 || n>RADIO_PACKET_MAX || u16(p+2)!=n-6 || p[0]>=RADIO_ENDPOINTS || (p[1]&~3u))
        return RADIO_HTC_FORMAT;
    r->htc.check=RADIO_HTC_CHECK_ENDPOINT;
    if(p[0] && !r->endpoints[p[0]].service) return RADIO_HTC_FORMAT;
    r->htc.check=RADIO_HTC_CHECK_TRAILER;
    size_t trailer=(p[1]&2u) ? p[4]:0;
    if(trailer>n-6 || ((p[1]&2u) && trailer<2)) return RADIO_HTC_FORMAT;
    /* Parse transactionally: malformed/duplicate credit returns cannot mutate
       available credits or debts before the entire trailer has been checked. */
    uint16_t returned[RADIO_ENDPOINTS]={0}; unsigned total=0;
    uint32_t lookahead=0; bool have_lookahead=false;
    for(size_t at=n-trailer;at<n;) {
        if(n-at<2) return RADIO_HTC_FORMAT;
        uint8_t id=p[at++], bytes=p[at++];
        if(bytes>n-at) return RADIO_HTC_FORMAT;
        if(id==1) {
            r->htc.check=RADIO_HTC_CHECK_CREDIT_REPORT;
            if(!bytes || bytes%2) return RADIO_HTC_CREDITS;
            for(unsigned i=0;i<bytes;i+=2) {
                unsigned e=p[at+i], count=p[at+i+1];
                if(!e || e>=RADIO_ENDPOINTS || !r->endpoints[e].service ||
                   count+returned[e]>r->endpoints[e].debt) return RADIO_HTC_CREDITS;
                returned[e]+=(uint16_t)count; total+=count;
            }
        } else if(id==2) {
            if(bytes!=6 || have_lookahead) return RADIO_HTC_FORMAT;
            have_lookahead=true;
            if((p[at]^p[at+5])==255u) {
                lookahead=u32(p+at+1);
                if((lookahead&255u)>=RADIO_ENDPOINTS || (lookahead>>16)>RADIO_PACKET_MAX-6)
                    return RADIO_HTC_FORMAT;
            }
        } /* Unknown, length-checked trailer records are ignored. */
        r->htc.check=RADIO_HTC_CHECK_TRAILER;
        at+=bytes;
    }
    r->htc.check=RADIO_HTC_CHECK_CREDIT_REPORT;
    if(total+r->credit_available>r->credit_total) return RADIO_HTC_CREDITS;
    for(unsigned i=1;i<RADIO_ENDPOINTS;++i) r->endpoints[i].debt-=returned[i];
    r->credit_available+=(uint16_t)total;
    r->credit_returned+=(uint16_t)total;
    d->lookahead=lookahead;
    *ep=p[0]; *payload=p+6; *length=n-6-trailer;
    r->htc.payload_bytes=(uint16_t)*length;
    r->htc.check=RADIO_HTC_CHECK_NONE;
    return RADIO_OK;
}

static bool mac_valid(const uint8_t *p)
{
    uint8_t any=0;
    for(unsigned i=0;i<6;++i) any|=p[i];
    return any && !(p[0]&1);
}
static bool frequency_valid(uint16_t f)
{ return (f>=2412 && f<=2472 && (f-2412)%5==0) || f==2484; }
static RadioError channel_list(RadioResult *r,const uint8_t *p,size_t n)
{
    RadioChannelDiagnostic *h=&r->channel;
    memset(h,0,sizeof(*h)); h->payload_bytes=(uint16_t)n; h->entry_index=UINT8_MAX;
    /* Calico Ar6kWmiChannelList and the pinned Linux WMI_CHANNEL_LIST_REPLY
       describe reserved/count bytes followed by little-endian MHz words.
       M2-004 observed count 13 in a 30-byte body (28 required). Both reference
       receivers consume only count entries. The surplus word's meaning is
       unknown; it must never add a channel to the accepted list. */
    if(n>=2) {
        h->reserved=p[0]; h->count=p[1]; h->expected_bytes=(uint16_t)(2u+2u*p[1]);
        h->header_valid=true;
    }
    h->check=RADIO_CHANNEL_CHECK_STATE;
    if(!r->wmi_ready || r->stage!=RADIO_CHANNEL_QUERY || r->channels_ready) return RADIO_CHANNEL_LIST;
    h->check=RADIO_CHANNEL_CHECK_HEADER;
    if(n<2) return RADIO_CHANNEL_LIST;
    h->check=RADIO_CHANNEL_CHECK_COUNT;
    if(!p[1] || p[1]>RADIO_CHANNELS) return RADIO_CHANNEL_LIST;
    h->check=RADIO_CHANNEL_CHECK_LENGTH;
    size_t required=2u+2u*p[1];
    /* This profile permits the compact form or one observed surplus word,
       never a partial word, missing entries, or arbitrary trailing data. */
    if(n!=required && n!=required+2u) return RADIO_CHANNEL_LIST;
    for(unsigned i=0;i<p[1];++i) {
        uint16_t f=u16(p+2+2*i);
        h->entry_index=(uint8_t)i; h->frequency=f; h->entry_valid=true;
        h->check=RADIO_CHANNEL_CHECK_FREQUENCY;
        if(!frequency_valid(f)) return RADIO_CHANNEL_LIST;
        h->check=RADIO_CHANNEL_CHECK_DUPLICATE;
        for(unsigned j=0;j<i;++j) if(f==u16(p+2+2*j)) return RADIO_CHANNEL_LIST;
    }
    r->channel_count=p[1];
    for(unsigned i=0;i<p[1];++i) r->channels[i]=u16(p+2+2*i);
    r->channels_ready=true;
    h->check=RADIO_CHANNEL_CHECK_NONE;
    h->entry_index=UINT8_MAX; h->frequency=0; h->entry_valid=false;
    return RADIO_OK;
}
static RadioError bss(RadioTransport *d,const uint8_t *p,size_t n)
{
    RadioResult *r=&d->result;
    /* Nintendo READY selects the full 16-byte header, then beacon fixed
       timestamp/interval/capabilities (12 bytes), then bounded 802.11 IEs. */
    if(n<28 || !mac_valid(p+6)) return RADIO_WMI_FORMAT;
    uint16_t f=u16(p);
    if(!frequency_valid(f) || p[2]>2) return RADIO_WMI_FORMAT;
    bool on_list=false;
    for(unsigned i=0;i<r->channel_count;++i) if(r->channels[i]==f) on_list=true;
    if(!on_list) return RADIO_CHANNEL_LIST;
    const uint8_t *ssid=NULL; size_t ssid_len=0; bool rsn=false;
    for(size_t at=28;at<n;) {
        if(n-at<2) return RADIO_WMI_FORMAT;
        unsigned id=p[at++], len=p[at++];
        if(len>n-at) return RADIO_WMI_FORMAT;
        if(id==0) {
            if(ssid || len>32) return RADIO_WMI_FORMAT;
            ssid=p+at; ssid_len=len;
        } else if(id==48) {
            if(rsn || len<2 || u16(p+at)!=1) return RADIO_WMI_FORMAT;
            rsn=true;
        }
        at+=len;
    }
    if(!ssid) return RADIO_WMI_FORMAT;
    if(r->bss_events==UINT16_MAX) return RADIO_WMI_FORMAT;
    ++r->bss_events;
    bool match=d->config && d->config->ssid_length && ssid_len==d->config->ssid_length &&
               !memcmp(ssid,d->config->ssid,ssid_len);
    unsigned index=0;
    while(index<r->ap_count && memcmp(r->aps[index].bssid,p+6,6)) ++index;
    if(index==r->ap_count) {
        if(index==RADIO_AP_MAX) {
            ++r->ap_overflow;
            if(!match) return RADIO_OK;
            /* Keep the known AP observable even in a crowded environment. */
            index=0;
            while(index<RADIO_AP_MAX && r->aps[index].target_match) ++index;
            if(index==RADIO_AP_MAX) return RADIO_OK;
            memset(&r->aps[index],0,sizeof(r->aps[index]));
        } else ++r->ap_count;
    }
    RadioAp *a=&r->aps[index];
    if(match && !a->target_match) ++r->target_count;
    a->target_match|=match; memcpy(a->bssid,p+6,6);
    a->frequency=f; a->rssi=(int16_t)u16(p+4);
    a->security=(uint8_t)(((u16(p+26)&16u) ? 1u:0u)|(rsn ? 2u:0u));
    return RADIO_OK;
}
RadioError radio_decode_wmi(RadioTransport *d,const uint8_t *p,size_t n)
{
    if(!d || !p) return RADIO_ARGUMENT;
    if(n<2 || n>RADIO_PACKET_MAX-6) return RADIO_WMI_FORMAT;
    RadioResult *r=&d->result;
    uint16_t id=u16(p); p+=2; n-=2;
    r->last_event=id; r->last_event_size=(uint16_t)n;
    switch(id) {
    case 0x1001:
        if(n!=16 || r->wmi_ready || !mac_valid(p)) return RADIO_WMI_FORMAT;
        r->phy=p[6]; r->wmi_version=u32(p+8);
        r->wmi_version12=u16(p+12); r->wmi_version14=u16(p+14);
        r->wmi_ready=true; return RADIO_OK;
    case 0x000e:
        return channel_list(r,p,n);
    case 0x1004:
        if(!r->wmi_ready || r->stage!=RADIO_PASSIVE_SCAN || r->scan_done) return RADIO_WMI_FORMAT;
        return bss(d,p,n);
    case 0x100a:
        if(r->stage!=RADIO_PASSIVE_SCAN || r->scan_done || n!=4) return RADIO_WMI_FORMAT;
        r->scan_status=u32(p); r->scan_done=true;
        return r->scan_status ? RADIO_SCAN_FAILED:RADIO_OK;
    case 0x1005:
        /* Pinned Linux WMI_CMD_ERROR_EVENT: u16 commandId, u8 errorCode.
           Preserve the existing terminal error even when fields are truncated. */
        r->wmi_command_error_valid=n>=3;
        r->wmi_command_error_id=n>=3 ? u16(p):0;
        r->wmi_command_error_code=n>=3 ? p[2]:0;
        return RADIO_WMI_COMMAND_ERROR;
    case 0x100d: return RADIO_TARGET_ERROR; /* WMI_ERROR_REPORT_EVENTID */
    default: ++r->unknown_events; return RADIO_OK;
    }
}
