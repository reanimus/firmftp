/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wifi_session.h"
#include "net_ip.h"
#include <string.h>

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0]|(uint16_t)p[1]<<8); }
static uint16_t be16(const uint8_t *p) { return (uint16_t)((uint16_t)p[0]<<8|p[1]); }
static uint32_t le32(const uint8_t *p) { return le16(p)|(uint32_t)le16(p+2)<<16; }
static bool suite(const uint8_t *p,uint8_t type)
{ return !memcmp(p,(const uint8_t[]){0,0x0f,0xac},3) && p[3]==type; }
static bool frequency(uint16_t f) { return f>=2412 && f<=2472 && !((f-2412)%5); }
static bool nonzero(const uint8_t *p,size_t n)
{ unsigned v=0; for(size_t i=0;i<n;++i) v|=p[i]; return v!=0; }

/* RSN IE body only. Bounded count arithmetic and complete optional fields.
 * Select CCMP-128 + PSK, never TKIP, SAE-only, or required PMF. An AP advertising
 * optional PMF/SAE alongside PSK is eligible for the explicitly selected WPA2
 * path; this is not a security negotiation or authentication result. */
bool wifi_rsn_parse(const uint8_t *p,size_t n,WifiRsn *out)
{
    if(!out) return false;
    memset(out,0,sizeof(*out)); WifiRsn r={0};
    if(!p || n<18 || n>255 || le16(p)!=1) return false;
    r.ccmp_group=suite(p+2,4); size_t at=6;
    unsigned count=le16(p+at); at+=2;
    if(!count || count>16 || count>(n-at)/4) return false;
    for(unsigned i=0;i<count;++i,at+=4) r.ccmp_pairwise|=suite(p+at,4);
    if(n-at<2) return false;
    count=le16(p+at); at+=2;
    if(!count || count>16 || count>(n-at)/4) return false;
    for(unsigned i=0;i<count;++i,at+=4) r.psk|=suite(p+at,2);
    if(at<n) {
        if(n-at<2) return false;
        r.capabilities=le16(p+at); at+=2;
        r.mfpr=(r.capabilities&0x40)!=0; r.mfpc=(r.capabilities&0x80)!=0;
        if(r.mfpr && !r.mfpc) return false;
    }
    if(at<n) {
        if(n-at<2) return false;
        count=le16(p+at); at+=2;
        if(count>16 || count>(n-at)/16) return false;
        at+=count*16;
    }
    if(at<n) {
        /* Optional group-management suite follows the PMKID count/list. */
        if(n-at!=4 || !r.mfpc) return false;
        at+=4;
    }
    if(at!=n) return false;
    r.valid=true; *out=r; return true;
}
void wifi_prepare(WifiSession *d,const WifiConfig *config)
{ if(d) { memset(d,0,sizeof(*d)); d->config=config; } }
void wifi_observe_scan(void *ctx,const uint8_t *p,size_t n)
{
    WifiSession *d=ctx;
    if(!d || !d->config || !p || n<2 || n>RADIO_PACKET_MAX) return;
    uint16_t event=le16(p); p+=2; n-=2;
    if(event==0x1001 && n==16 && !(p[0]&1) && nonzero(p,6)) {
        memcpy(d->mac,p,6); d->result.mac_seen=true;
        /* Exact READY identity observed in M2-003 through M2-006. Other
         * protocol versions must stop before the unproven connect commands. */
        d->result.profile_known=p[6]==2 && le32(p+8)==0x230000eb &&
                                le16(p+12)==2 && le16(p+14)==3;
        return;
    }
    if(event!=0x1004 || n<28 || !d->config->ssid_length || d->config->ssid_length>32)
        return;
    const uint8_t *ssid=NULL,*rsn=NULL,*rsnxe=NULL; size_t ssid_n=0,rsn_n=0,rsnxe_n=0;
    for(size_t at=28;at<n;) {
        if(n-at<2) return;
        unsigned id=p[at++],len=p[at++]; if(len>n-at) return;
        if(id==0) { if(ssid || len>32) return; ssid=p+at; ssid_n=len; }
        if(id==48) { if(rsn) return; rsn=p+at; rsn_n=len; }
        if(id==244) { if(rsnxe || len<1 || len>16 || (p[at]&15)+1u!=len) return; rsnxe=p+at; rsnxe_n=len; }
        at+=len;
    }
    if(!ssid || ssid_n!=d->config->ssid_length || memcmp(ssid,d->config->ssid,ssid_n)) return;
    ++d->result.bss_matches;
    WifiRsn parsed;
    if(!rsn || !(le16(p+26)&16)) { ++d->result.unsupported_security; return; }
    if(!wifi_rsn_parse(rsn,rsn_n,&parsed)) { ++d->result.malformed_rsn; return; }
    if(!parsed.ccmp_group || !parsed.ccmp_pairwise || !parsed.psk || parsed.mfpr ||
       !frequency(le16(p)) || (p[6]&1) || !nonzero(p+6,6)) {
        ++d->result.unsupported_security; return;
    }
    ++d->result.eligible_events;
    int16_t rssi=(int16_t)le16(p+4);
    if(!d->result.selected || rssi>d->result.selected_rssi) {
        memcpy(d->bssid,p+6,6);
        d->result.selected=true; d->result.security_compatible=true;
        d->result.selected_frequency=le16(p); d->result.selected_rssi=rssi;
        d->result.rsn_capabilities=parsed.capabilities;
        d->ap_rsn[0]=48; d->ap_rsn[1]=(uint8_t)rsn_n; memcpy(d->ap_rsn+2,rsn,rsn_n); d->ap_rsn_bytes=(uint16_t)(rsn_n+2);
        d->ap_rsnxe_bytes=0;
        if(rsnxe) { d->ap_rsnxe[0]=244; d->ap_rsnxe[1]=(uint8_t)rsnxe_n; memcpy(d->ap_rsnxe+2,rsnxe,rsnxe_n); d->ap_rsnxe_bytes=(uint16_t)(rsnxe_n+2); }
    }
}
WifiSessionError wifi_decode_event(WifiSession *d,const uint8_t *p,size_t n)
{
    if(!d || !p || n<2 || n>RADIO_PACKET_MAX-6) return WIFI_EVENT_FORMAT;
    WifiSessionResult *r=&d->result; uint16_t event=le16(p); p+=2; n-=2;
    ++r->control_frames; r->last_event=event; r->last_event_bytes=(uint16_t)n;
    if(event==0x1005) {
        r->command_error_valid=n>=3;
        r->command_error_id=n>=3 ? le16(p):0;
        r->command_error_code=n>=3 ? p[2]:0;
        return WIFI_WMI_ERROR;
    }
    if(event==0x100d) return WIFI_WMI_ERROR;
    if(event==0x1002) {
        r->assoc_bytes=(uint16_t)n;
        if(n<19 || r->stage!=WIFI_ASSOC_WAIT || r->associated) return WIFI_EVENT_FORMAT;
        r->beacon_ie_bytes=p[16]; r->assoc_request_bytes=p[17]; r->assoc_response_bytes=p[18];
        size_t tail=(size_t)p[16]+p[17]+p[18];
        /* Pinned packed WMI_CONNECT_EVENT has 19 fixed bytes plus assocInfo[1].
         * Only declared bytes are consumed; allow the one-byte array placeholder. */
        if(tail>n-19 || n-19-tail>1 || (p[17] && p[17]<4) || (p[18] && p[18]<6))
            return WIFI_EVENT_FORMAT;
        if(le16(p)!=r->selected_frequency || memcmp(p+2,d->bssid,6) || le32(p+12)!=1)
            return WIFI_ASSOC_MISMATCH;
        r->associated=true; return WIFI_OK;
    }
    if(event==0x1003) {
        r->disconnect_bytes=(uint16_t)n; r->disconnect_valid=false;
        r->disconnect_status=0; r->disconnect_reason=0;
        r->disconnect_full=n>=10;
        r->disconnect_assoc_bytes=0; r->disconnect_tail_bytes=0;
        if(n>=10) {
            r->disconnect_assoc_bytes=p[9]; r->disconnect_tail_bytes=(uint16_t)(n-10);
            /* Pinned WMI_DISCONNECT_EVENT has 10 fixed bytes + assocInfo[1].
             * As for CONNECT, bound the declared tail and permit at most that
             * one array placeholder; never consume or log its contents.
             * M3-008 recorded n=11 but not p[9]; length metadata above lets
             * the next physical run confirm or reject this explanation. */
            if((size_t)p[9]>n-10 || n-10-p[9]>1) return WIFI_EVENT_FORMAT;
            r->disconnect_status=le16(p); r->disconnect_reason=p[8];
        } else if(n==7 || n==9) {
            r->disconnect_status=0; r->disconnect_reason=p[6];
        } else return WIFI_EVENT_FORMAT;
        r->disconnect_valid=true;
        return WIFI_DISCONNECTED;
    }
    /* Informational events never imply association or authentication. */
    return WIFI_OK;
}
WifiSessionError wifi_decode_data(WifiSession *d,uint8_t ep,const uint8_t *p,size_t n)
{
    if(!d) return WIFI_DATA_FORMAT;
    WifiSessionResult *r=&d->result;
    memset(&r->frame,0,sizeof(r->frame)); r->frame.check=NET_FRAME_ARGUMENT;
    if(!d->link || !p || !ep || ep>=RADIO_ENDPOINTS ||
       !(d->link->data_endpoints&(1u<<ep))) return WIFI_DATA_FORMAT;
    ++r->data_frames; r->data_endpoint=ep; r->data_bytes=(uint16_t)n;
    r->data_info=n>=2 ? p[1]:0; r->ethertype=0;
    NetFrameCheck check=net_nwm_frame(p,n,&r->frame);
    if(check==NET_FRAME_SNAP) {
        /* Unsupported protocol is a counted per-packet discard. It cannot
         * reach authentication/lwIP, set readiness or reset any deadline. */
        ++r->ignored_data;
        if(r->frame.llc_snap) ++r->unsupported_oui; else ++r->unsupported_llc;
        r->ignored_frame=r->frame; return WIFI_OK;
    }
    if(check) return WIFI_DATA_FORMAT;
    /* Shared framing removes only validated minimum Ethernet padding. */
    const uint8_t *eth=p+2; size_t ethernet_n=14u+r->frame.declared;
    r->ethertype=r->frame.ethertype;
    if(r->frame.padding) {
        ++r->padded_frames; r->padding_bytes+=r->frame.padding;
        if(r->ethertype==0x806) ++r->padded_arp_frames;
        if(r->ethertype==0x800) ++r->padded_ip_frames;
    }
    if(r->ethertype!=0x888e) {
        if(d->dhcp_probe && net_ip_result()->started && !net_ip_result()->stopped &&
           d->auth && d->auth->result.key_mask==3 && (r->ethertype==0x800 || r->ethertype==0x806)) {
            uint8_t frame[NET_ETH_MAX]; size_t bytes=sizeof(frame);
            if(!net_nwm_to_eth(p,n,frame,&bytes)) return WIFI_DATA_FORMAT;
            net_ip_input(frame,bytes); memset(frame,0,sizeof(frame));
        } else ++r->ignored_data;
        return WIFI_OK;
    }
    ++r->eapol_frames;
    if(!r->associated || (r->stage!=WIFI_EAPOL_WAIT && r->stage!=WIFI_AUTH_TX && r->stage!=WIFI_AUTH_WAIT &&
       !(d->dhcp_probe && r->stage>=WIFI_M4_TX)) ||
       memcmp(eth,d->mac,6) || memcmp(eth+6,d->bssid,6)) return WIFI_EAPOL_FORMAT;
    const uint8_t *e=eth+22; size_t size=ethernet_n-22;
    if(size<99 || size>512) return WIFI_EAPOL_FORMAT;
    r->eapol_version=e[0]; r->descriptor=e[4]; r->key_info=be16(e+5);
    r->key_length=be16(e+7); r->key_data_bytes=be16(e+97);
    if(d->auth) {
        WifiAuthError error=wifi_auth_receive(d->auth,e,size,d->mac,d->bssid);
        r->eapol_m1=d->auth->result.m1_seen;
        return error ? WIFI_AUTH_FAILED:WIFI_OK;
    }
    if(e[0]<1 || e[0]>3 || e[1]!=3 || be16(e+2)!=size-4 || e[4]!=2 ||
       r->key_info!=0x008a || r->key_length!=16 ||
       r->key_data_bytes!=size-99 || !nonzero(e+17,32) || nonzero(e+81,16))
        return WIFI_EAPOL_FORMAT;
    /* Message-1 key data may contain PMKID KDEs. Validate bounds only; no PMK
     * exists in this probe and no unauthenticated KDE is acted upon. */
    for(size_t at=99;at<size;) {
        if(size-at<2 || e[at+1]>size-at-2) return WIFI_EAPOL_FORMAT;
        at+=2u+e[at+1];
    }
    r->eapol_m1=true; return WIFI_OK;
}
