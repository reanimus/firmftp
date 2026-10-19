/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wifi_session.h"
#include "net_ip.h"
#include <string.h>

static void p16(uint8_t *p,uint16_t n) { p[0]=(uint8_t)n; p[1]=(uint8_t)(n>>8); }
static void p32(uint8_t *p,uint32_t n) { p16(p,(uint16_t)n); p16(p+2,(uint16_t)(n>>16)); }
static uint32_t now(WifiSession *d)
{
    uint32_t t=d->link->ticks(d->link->ctx);
    uint64_t delta=(uint32_t)(t-d->last_tick)+(uint64_t)d->tick_remainder;
    d->last_tick=t;d->clock_ms+=(uint32_t)(delta/d->link->ticks_per_ms);
    d->tick_remainder=(uint32_t)(delta%d->link->ticks_per_ms);return t;
}
static uint32_t milliseconds(WifiSession *d) {(void)now(d);return d->clock_ms;}
static bool expired(WifiSession *d,uint32_t t,uint32_t ms)
{ return (uint32_t)(now(d)-t)>=ms*d->link->ticks_per_ms; }
static void stage(WifiSession *d,WifiSessionStage s)
{
    d->result.stage=s; d->result.stage_ticks[s]=now(d)-d->started;
    if(d->notify) d->notify(s);
}
static WifiSessionError service(WifiSession *d)
{
    if(d->link->cancel(d->link->ctx)) return WIFI_CANCELLED;
    wifi_auth_tick(d->auth,milliseconds(d));
    if(d->auth && d->auth->result.error) return WIFI_AUTH_FAILED;
    if(d->group_servicing) {
        if(expired(d,d->group_started,6000)) return WIFI_GROUP_TIMEOUT;
        /* Keep lwIP timers and bounded RX callbacks live during credit waits.
         * IP TX stays queued until the ordered key transaction completes. */
        uint32_t ms=milliseconds(d);
        net_ip_tick(ms);
        if(d->ftp_config) ftp_server_tick(ms);
        if(tcp_diag_result()->started && !tcp_diag_result()->stopped) {
            tcp_diag_tick(ms);
            if(tcp_diag_result()->error) return TCP_DIAG_FAILED;
        }
    }
    return !d->ftp_config&&expired(d,d->started,d->tcp_probe ? TCP_DIAG_SESSION_MS:(d->dhcp_probe ? 35000:20000)) ? WIFI_DEADLINE:WIFI_OK;
}
static WifiSessionError poll(WifiSession *d)
{
    WifiSessionError e=service(d); if(e) return e;
    uint8_t ep; const uint8_t *p; size_t n;
    /* FTP storage completes independently on ARM9. A 20ms radio wait on each
     * iteration delayed every 1KiB read/queue step even when no RX was needed. */
    uint32_t budget=d->result.stage==FTP_SERVING ? 1:20;
    uint32_t before=now(d);
    RadioError wire=d->link->receive(d->link->ctx,budget,&ep,&p,&n);
    uint32_t spent=now(d)-before;++d->result.rx_polls;d->result.rx_poll_ticks+=spent;
    if(spent>d->result.rx_poll_max_ticks) d->result.rx_poll_max_ticks=spent;
    if(wire==RADIO_HTC_TIMEOUT) {++d->result.rx_poll_timeouts;return WIFI_OK;}
    if(wire) { d->result.transport_error=wire; return wire==RADIO_CANCELLED ? WIFI_CANCELLED:WIFI_TRANSPORT; }
    if(!n) return WIFI_OK; /* Validated HTC credit-only frame. */
    return ep==d->link->control_endpoint ? wifi_decode_event(d,p,n):wifi_decode_data(d,ep,p,n);
}
static WifiSessionError command(WifiSession *d,uint16_t id,const uint8_t *p,size_t n)
{
    uint32_t start=now(d);
    d->result.last_command=id; d->result.last_command_bytes=(uint16_t)n;
    for(;;) {
        WifiSessionError e=service(d); if(e) return e;
        RadioError wire=d->link->command(d->link->ctx,id,p,n);
        if(!wire) return WIFI_OK;
        if(wire!=RADIO_HTC_CREDITS) {
            d->result.transport_error=wire;
            return wire==RADIO_CANCELLED ? WIFI_CANCELLED:WIFI_TRANSPORT;
        }
        if(expired(d,start,1000)) return WIFI_CREDIT_TIMEOUT;
        e=poll(d); if(e) return e;
    }
}
#define TRY(x) do { WifiSessionError e_=(x); if(e_) return e_; } while(0)
static WifiSessionError transmit_frame(WifiSession *d,const uint8_t *p,size_t n)
{
    uint32_t start=now(d);
    for(;;) {
        TRY(service(d));
        RadioError e=d->link->transmit(d->link->ctx,d->link->tx_endpoint,p,n);
        if(!e) return WIFI_OK;
        if(e!=RADIO_HTC_CREDITS) { d->result.transport_error=e; return e==RADIO_CANCELLED ? WIFI_CANCELLED:WIFI_TRANSPORT; }
        if(expired(d,start,1000)) return WIFI_CREDIT_TIMEOUT;
        TRY(poll(d));
    }
}
static WifiSessionError synchronize(WifiSession *d)
{
    /* Active Linux wmi_sync_point: BE traffic-class bit, followed by a SYNC
     * data message on that endpoint. Orders control/key changes with data. */
    const uint8_t map=1,sync[2]={0,2};
    TRY(command(d,4,&map,1)); TRY(transmit_frame(d,sync,sizeof(sync)));
    ++d->result.sync_submitted; return WIFI_OK;
}
static WifiSessionError drain_auth(WifiSession *d)
{
    const WifiAuthAction *action;
    while((action=wifi_auth_action(d->auth))) {
        if(d->auth_rejection_probe&&d->auth->completed) return WIFI_UNEXPECTED_AUTH;
        TRY(service(d));
        WifiSessionError e;
        if(action->kind==WIFI_ACTION_KEY) {
            TRY(synchronize(d));
            uint8_t key[51];memcpy(key,action->data,sizeof(key));
            e=command(d,0x16,key,sizeof(key));wifi_secret_clear(key,sizeof(key));
            if(e) return e;
            TRY(synchronize(d));++d->result.keys_submitted;
        } else {
            uint8_t frame[24+WIFI_AUTH_PACKET_MAX]={0};size_t n=action->bytes;
            if(n>512||n<4) return WIFI_AUTH_FAILED;
            memcpy(frame+2,d->bssid,6);memcpy(frame+8,d->mac,6);
            frame[14]=(uint8_t)((n+8)>>8);frame[15]=(uint8_t)(n+8);
            memcpy(frame+16,(const uint8_t[]){0xaa,0xaa,3,0,0,0,0x88,0x8e},8);
            memcpy(frame+24,action->data,n);
            e=transmit_frame(d,frame,n+24);wifi_secret_clear(frame,sizeof(frame));
            if(e) return e;
            ++d->result.data_tx_frames;d->result.data_tx_bytes+=(uint32_t)n+24;
        }
        wifi_auth_action_done(d->auth);
        if(d->auth->result.error) return WIFI_AUTH_FAILED;
    }
    return WIFI_OK;
}
static WifiSessionError authenticate_probe(WifiSession *d)
{
    uint8_t stream[64]={0};p32(stream+8,5000);stream[61]=0xff;
    stage(d,WIFI_AUTH_TX);TRY(command(d,5,stream,sizeof(stream)));
    uint32_t start=now(d);
    stage(d,WIFI_AUTH_WAIT);
    while(!wifi_auth_ready(d->auth)) {
        if(expired(d,start,6000)) return WIFI_AUTH_TIMEOUT;
        TRY(drain_auth(d));
        if(wifi_auth_ready(d->auth)) break;
        TRY(poll(d));
    }
    stage(d,WIFI_AUTH_VERIFIED);return WIFI_OK;
}
static WifiSessionError service_auth(WifiSession *d)
{
    if(!wifi_auth_action(d->auth)) return d->auth->result.error?WIFI_AUTH_FAILED:WIFI_OK;
    WifiSessionStage previous=d->result.stage;
    d->group_servicing=true;d->group_started=now(d);++d->result.group_updates;
    stage(d,WIFI_GROUP_UPDATE);WifiSessionError e=drain_auth(d);
    d->result.group_last_ticks=now(d)-d->group_started;
    if(d->result.group_last_ticks>d->result.group_max_ticks) d->result.group_max_ticks=d->result.group_last_ticks;
    d->group_servicing=false;
    if(!e) {d->result.stage=previous;if(d->notify) d->notify(previous);}
    return e;
}
static WifiSessionError flush_ip(WifiSession *d)
{
    /* Never called inside lwIP callbacks. At most four fixed queued packets. */
    for(unsigned i=0;i<NET_IP_TX_SLOTS;++i) {
        if(wifi_auth_action(d->auth)) break;
        size_t n; const uint8_t *p=net_ip_tx_peek(&n); if(!p) break;
        uint8_t wire[NET_ETH_MAX+10]; size_t bytes=sizeof(wire);
        if(!net_eth_to_nwm(p,n,wire,&bytes)) return NET_IP_RESOURCE;
        WifiSessionError e=transmit_frame(d,wire,bytes); memset(wire,0,sizeof(wire));
        if(e) return e;
        net_ip_tx_submitted();
    }
    return WIFI_OK;
}
static WifiSessionError dhcp_probe(WifiSession *d)
{
    if(!wifi_auth_ready(d->auth)) return WIFI_AUTH_FAILED;
    stage(d,WIFI_DHCP_WAIT); uint32_t start=now(d);
    if(!net_ip_start(d->mac,d->ip_seed,milliseconds(d))) return NET_IP_INIT;
    while(!net_ip_result()->ready) {
        if(expired(d,start,25000)) return WIFI_DHCP_TIMEOUT;
        TRY(service(d));
        TRY(service_auth(d));
        net_ip_tick(milliseconds(d));
        TRY(flush_ip(d)); TRY(poll(d));
    }
    stage(d,WIFI_DHCP_BOUND); start=now(d);
    if(d->ftp_config) {
        uint8_t lease[4];memcpy(lease,net_ip_result()->lease,4);
        if(!ftp_server_start(milliseconds(d),d->ftp_config,d->ftp_storage)) return TCP_DIAG_INIT_ERROR;
        stage(d,FTP_SERVING);
        for(;;) {
            TRY(service(d));TRY(service_auth(d));
            uint32_t ms=milliseconds(d);
            net_ip_tick(ms);
            if(!net_ip_result()->ready||memcmp(lease,net_ip_result()->lease,4)) return NET_IP_LOST;
            ftp_server_tick(ms);TRY(flush_ip(d));TRY(poll(d));
        }
    }
    if(d->tcp_probe) {
        uint8_t lease[4]; memcpy(lease,net_ip_result()->lease,4);
        if(!tcp_diag_start(milliseconds(d))) return TCP_DIAG_INIT_ERROR;
        stage(d,TCP_DIAG_WAIT);
        while(!tcp_diag_result()->done) {
            TRY(service(d));
            TRY(service_auth(d));
            uint32_t ms=milliseconds(d);
            net_ip_tick(ms);
            if(!net_ip_result()->ready || memcmp(lease,net_ip_result()->lease,4)) return NET_IP_LOST;
            tcp_diag_tick(ms);
            if(tcp_diag_result()->error) return TCP_DIAG_FAILED;
            if(tcp_diag_result()->accepted && d->result.stage==TCP_DIAG_WAIT) stage(d,TCP_DIAG_RUN);
            TRY(flush_ip(d)); TRY(poll(d));
        }
        stage(d,TCP_DIAG_DONE); return WIFI_OK;
    }
    while(!expired(d,start,2000)) {
        TRY(service_auth(d));
        net_ip_tick(milliseconds(d));
        if(!net_ip_result()->ready) return NET_IP_LOST;
        TRY(flush_ip(d)); TRY(poll(d));
    }
    return WIFI_OK;
}
static WifiSessionError run(WifiSession *d)
{
    WifiSessionResult *r=&d->result;
    stage(d,WIFI_SELECT);
    if(!r->mac_seen) return WIFI_MAC_MISSING;
    if(!r->profile_known) return WIFI_UNSUPPORTED_PROFILE;
    if(!r->selected || !r->security_compatible)
        return r->malformed_rsn ? WIFI_BAD_RSN:WIFI_NO_WPA2_AES_AP;
    if(d->auth && (!wifi_auth_set_ap(d->auth,d->ap_rsn,d->ap_rsn_bytes,
                                                   d->ap_rsnxe,d->ap_rsnxe_bytes))) return WIFI_ARGUMENT;
    stage(d,WIFI_CONFIGURE);
    /* One ar6014-nwm-11264 profile, observed in M3-001; never a variant sweep.
     * Sources/layouts and uncertainty: docs/M3-NETWORK.md. */
    const uint8_t performance=2,zero=0;
    TRY(command(d,0x12,&performance,1));
    /* NWM APP-IE uses u16 type/u16 len/IE/one spare byte. RSN: CCMP+PSK,
     * no PMF capability, no PMKID. This advertises WPA2, never open/TKIP. */
    uint8_t appie[27]={3,0,22,0}; memcpy(appie+4,wifi_rsn_ie,22);
    TRY(command(d,0x3f,appie,sizeof(appie)));
    uint8_t ssid[35]={0,1,0}; ssid[2]=d->config->ssid_length;
    memcpy(ssid+3,d->config->ssid,d->config->ssid_length);
    TRY(command(d,0x0a,ssid,sizeof(ssid)));
    /* Retain passive discovery policy; CONNECT_PROFILE_MATCH_DONE uses the
     * already verified BSS. M3-001 observed association/EAPOL with this tuple. */
    uint8_t params[20]={0};
    p16(params,0xffff); p16(params+2,0xffff); p16(params+4,0xffff);
    p16(params+8,200); params[10]=3; params[11]=0x10;
    TRY(command(d,8,params,sizeof(params)));
    uint8_t channel[6]={0,0,2,1,0,0}; p16(channel+4,r->selected_frequency);
    TRY(command(d,0x11,channel,sizeof(channel)));
    const uint8_t filter[8]={1,0,0,0,0,0,0,0};
    TRY(command(d,9,filter,sizeof(filter)));
    TRY(command(d,0x3d,&zero,1));
    uint8_t connect[52]={1,1,1,4,0,4,0,0};
    connect[7]=d->config->ssid_length; memcpy(connect+8,d->config->ssid,d->config->ssid_length);
    p16(connect+40,r->selected_frequency); memcpy(connect+42,d->bssid,6); connect[48]=8;
    stage(d,WIFI_ASSOC_WAIT); uint32_t start=now(d);
    TRY(command(d,1,connect,sizeof(connect)));
    while(!r->associated) {
        if(expired(d,start,10000)) return WIFI_ASSOC_TIMEOUT;
        TRY(poll(d));
    }
    stage(d,WIFI_EAPOL_WAIT); start=now(d);
    while(!r->eapol_m1) {
        if(expired(d,start,6000)) return WIFI_EAPOL_TIMEOUT;
        TRY(poll(d));
    }
    stage(d,WIFI_EAPOL_OBSERVED);
    if(d->auth) TRY(authenticate_probe(d));
    if(d->auth_rejection_probe) return WIFI_UNEXPECTED_AUTH;
    if(d->dhcp_probe) TRY(dhcp_probe(d));
    net_ip_stop();
    stage(d,WIFI_DISCONNECT); TRY(command(d,3,NULL,0));
    r->disconnect_submitted=true;
    return WIFI_OK; /* SDIO caller now resets radio and checks SD. */
}
WifiSessionError wifi_session_run(WifiSession *d,const WifiLink *link,void (*notify)(WifiSessionStage))
{
    if(!d) return WIFI_ARGUMENT;
    if(!d->config || !d->config->ssid_length || d->config->ssid_length>32 || !link ||
       !link->ticks || !link->cancel || !link->receive || !link->command ||
       !link->ticks_per_ms || link->ticks_per_ms>UINT32_MAX/(2u*TCP_DIAG_SESSION_MS) ||
       ((d->tcp_probe||d->ftp_config) && !d->dhcp_probe) ||
       (d->ftp_config && (d->tcp_probe||!d->ftp_storage)) ||
       (d->auth_rejection_probe && (!d->auth || !d->result.bad_pmk_substituted || d->dhcp_probe || d->tcp_probe)) ||
       !link->control_endpoint || link->control_endpoint>=RADIO_ENDPOINTS ||
       !link->data_endpoints || (link->data_endpoints&1u) ||
       (link->data_endpoints&(1u<<link->control_endpoint)) ||
       (d->auth && (!d->auth->result.initialized || !link->transmit || !link->tx_endpoint ||
                    link->tx_endpoint>=RADIO_ENDPOINTS || !(link->data_endpoints&(1u<<link->tx_endpoint)))))
    {
        net_ip_stop();
        wifi_auth_clear(d->auth);
        return d->result.error=WIFI_ARGUMENT;
    }
    d->link=link; d->notify=notify; d->last_tick=d->started=link->ticks(link->ctx);
    d->clock_ms=d->tick_remainder=0;
    WifiSessionError e=run(d); d->result.elapsed_ticks=now(d)-d->started;
    d->result.error=e;
    ftp_server_stop();
    /* Close data/control sockets immediately, then drain the one in-flight SD
     * job and release handles before the caller performs its SD recheck/log. */
    while(!ftp_server_drained()) {
        (void)link->cancel(link->ctx); /* UI heartbeat still runs during cleanup. */
        ftp_server_tick(milliseconds(d));
    }
    net_ip_stop(); /* Link loss, timeout and cancellation invalidate all IP state. */
    wifi_auth_clear(d->auth);
    memset(d->mac,0,sizeof(d->mac)); memset(d->bssid,0,sizeof(d->bssid));
    d->link=NULL; d->notify=NULL;
    return e;
}
const char *wifi_error_name(WifiSessionError e)
{
    static const char *const names[]={"OK","ARGUMENT","NO_WPA2_AES_AP","BAD_RSN","MAC_MISSING",
        "CANCELLED","DEADLINE","TRANSPORT","CREDIT_TIMEOUT","WMI_ERROR","EVENT_FORMAT",
        "ASSOC_TIMEOUT","DISCONNECTED","ASSOC_MISMATCH","DATA_FORMAT","EAPOL_FORMAT","EAPOL_TIMEOUT",
        "UNSUPPORTED_PROFILE","AUTH_FAILED","AUTH_TIMEOUT","IP_INIT","DHCP_TIMEOUT","IP_LOST","IP_RESOURCE",
        "TCP_INIT","TCP_FAILED","GROUP_TIMEOUT","UNEXPECTED_AUTH"};
    return (unsigned)e<sizeof(names)/sizeof(*names) ? names[e]:"UNKNOWN";
}
const char *wifi_stage_name(WifiSessionStage s)
{
    static const char *const names[]={"WPA2 AP SELECT","ASSOC CONFIG","ASSOC WAIT",
        "EAPOL WAIT","EAPOL OBSERVED","DISCONNECT","EAPOL M2 TX","EAPOL M3 WAIT","WPA2 MIC VERIFIED",
        "EAPOL M4 TX","KEY INSTALL","DHCP WAIT","DHCP BOUND","TCP CLIENT WAIT","TCP STREAM RUN","TCP STREAM DONE","GROUP KEY UPDATE","FTP SERVING"};
    return (unsigned)s<WIFI_STAGE_COUNT ? names[s]:"UNKNOWN";
}
