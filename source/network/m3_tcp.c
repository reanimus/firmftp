/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "m3_tcp.h"
#include "m3_auth.h"
#include "m3_ip.h"
#include "m3_lwip_hooks.h"
#include "lwip/tcp.h"
#include "lwip/priv/tcp_priv.h"
#include "lwip/timeouts.h"
#include "lwip/sys.h"
#include <string.h>
static M3Stream stream;
static M3TcpResult result;
static struct tcp_pcb *listener,*connection;
static struct pbuf *pending;
static uint16_t offset;
static uint32_t started,last_progress,close_started;
static uint8_t isn_secret[20];
static bool seeded,crypto_failed;
static void fail(M3TcpError e) { if(!result.error) result.error=e; }
bool m3_tcp_seed(const uint8_t pmk[32],const uint8_t snonce[32])
{
    if(result.started && !result.stopped) return false;
    m3_secret_clear(isn_secret,sizeof(isn_secret)); seeded=false; crypto_failed=false;
    if(!pmk || !snonce) return false;
    uint8_t input[50]; memcpy(input,"firmftp tcp isn v1",18); memcpy(input+18,snonce,32);
    seeded=m3_hmac_sha1(pmk,32,input,sizeof(input),isn_secret);
    if(!seeded) m3_secret_clear(isn_secret,sizeof(isn_secret));
    m3_secret_clear(input,sizeof(input)); return seeded;
}
u32_t m3_tcp_isn(const ip_addr_t *local,u16_t lp,const ip_addr_t *remote,u16_t rp)
{
    /* RFC6528: 4-us clock + keyed connection tuple. Private per-boot key is
     * HMAC(PMK, domain || OS-generated SNonce); neither time nor LWIP_RAND is
     * the key. IPv4 only. No key/tuple/sequence value is logged. */
    uint8_t tuple[12],hash[20]; memcpy(tuple,&ip_2_ip4(local)->addr,4);
    memcpy(tuple+4,&ip_2_ip4(remote)->addr,4);
    tuple[8]=(uint8_t)(lp>>8); tuple[9]=(uint8_t)lp;
    tuple[10]=(uint8_t)(rp>>8); tuple[11]=(uint8_t)rp;
    if(!seeded || !m3_hmac_sha1(isn_secret,sizeof(isn_secret),tuple,sizeof(tuple),hash)) {
        m3_secret_clear(hash,sizeof(hash)); m3_secret_clear(tuple,sizeof(tuple));
        crypto_failed=true; return 0;
    }
    u32_t v=(u32_t)hash[0]<<24|(u32_t)hash[1]<<16|(u32_t)hash[2]<<8|hash[3];
    m3_secret_clear(hash,sizeof(hash)); m3_secret_clear(tuple,sizeof(tuple));
    return sys_now()*250u+v;
}
static void discard_pending(void)
{
    if(pending) pbuf_free(pending);
    pending=NULL; offset=0; result.pending=0;
}
static err_t received(void *arg,struct tcp_pcb *pcb,struct pbuf *p,err_t e)
{
    (void)arg; (void)pcb;
    if(e!=ERR_OK) { if(p) pbuf_free(p); fail(M3_TCP_CONNECTION); return ERR_OK; }
    if(!p) { result.peer_fin=true; return ERR_OK; }
    if(pending) { ++result.refused; return ERR_MEM; } /* lwIP retains ownership. */
    pending=p; offset=0; result.received+=p->tot_len; result.pending=p->tot_len;
    if(result.pending>result.pending_high) result.pending_high=result.pending;
    return ERR_OK; /* Application owns p. No receive-window credit yet. */
}
static err_t sent(void *arg,struct tcp_pcb *pcb,u16_t n)
{
    (void)arg; (void)pcb;
    if(n>result.queued-result.acked) fail(M3_TCP_RESOURCE);
    else result.acked+=n;
    if(n) last_progress=sys_now();
    return ERR_OK;
}
static void lost(void *arg,err_t e)
{
    (void)arg; connection=NULL; discard_pending();
    if(!(result.closing && e==ERR_CLSD)) fail(M3_TCP_CONNECTION);
}
static err_t accepted(void *arg,struct tcp_pcb *pcb,err_t e)
{
    (void)arg;
    if(e!=ERR_OK || result.accepted || result.error || crypto_failed) {
        ++result.busy; tcp_abort(pcb); return ERR_ABRT;
    }
    result.accepted=true; connection=pcb; last_progress=sys_now();
    tcp_recv(pcb,received); tcp_sent(pcb,sent); tcp_err(pcb,lost);
    tcp_nagle_disable(pcb); return ERR_OK;
}
static bool owns_active(void)
{
    for(const struct tcp_pcb *p=tcp_active_pcbs;p;p=p->next)
        if(p->local_port==M3_TCP_PORT) return true;
    return false;
}
bool m3_tcp_start(uint32_t now)
{
    if(listener || connection || pending || (result.started && !result.stopped)) return false;
    memset(&result,0,sizeof(result)); started=last_progress=now;
    if(!seeded || crypto_failed) { fail(M3_TCP_CRYPTO); return false; }
    if(!m3_ip_result()->ready) { fail(M3_TCP_INIT); return false; }
    m3_stream_init(&stream,M3_STREAM_MIN_MS);
    if(stream.result.error) { fail(M3_TCP_CRYPTO); return false; }
    struct tcp_pcb *pcb=tcp_new_ip_type(IPADDR_TYPE_V4);
    if(!pcb) { fail(M3_TCP_INIT); return false; }
    if(tcp_bind(pcb,IP_ANY_TYPE,M3_TCP_PORT)!=ERR_OK) {
        tcp_abort(pcb); fail(M3_TCP_INIT); return false;
    }
    listener=tcp_listen(pcb);
    if(!listener) { tcp_abort(pcb); fail(M3_TCP_INIT); return false; }
    tcp_accept(listener,accepted); result.started=true; return true;
}
static void pump_stream(void)
{
    /* Bounded 16 steps, <=256 RX bytes or <=1024 TX bytes per step. No radio
     * or filesystem calls. TCP_WRITE_FLAG_COPY makes peek lifetime explicit. */
    uint8_t input[256];
    for(unsigned step=0;step<16 && connection && !result.error;++step) {
        size_t n; const uint8_t *p=m3_stream_peek(&stream,&n);
        if(p) {
            if(n>1024) n=1024;
            if(n>tcp_sndbuf(connection)) n=tcp_sndbuf(connection);
            if(!n) break;
            err_t e=tcp_write(connection,p,(u16_t)n,TCP_WRITE_FLAG_COPY);
            if(e==ERR_MEM) break;
            if(e!=ERR_OK || !m3_stream_queued(&stream,n)) { fail(M3_TCP_RESOURCE); break; }
            result.queued+=(uint32_t)n;
        } else if(pending) {
            n=pending->tot_len-offset; if(n>sizeof(input)) n=sizeof(input);
            if(pbuf_copy_partial(pending,input,(u16_t)n,offset)!=n) { fail(M3_TCP_RESOURCE); break; }
            size_t used=m3_stream_feed(&stream,input,n,sys_now());
            if(used) {
                offset+=(uint16_t)used; result.consumed+=(uint32_t)used;
                result.pending=(uint16_t)(pending->tot_len-offset);
                tcp_recved(connection,(u16_t)used); last_progress=sys_now();
                if(offset==pending->tot_len) discard_pending();
            }
            if(stream.result.error) fail(M3_TCP_PROTOCOL);
            if(!used) break;
        } else break;
    }
    if(connection) {
        err_t e=tcp_output(connection);
        if(e!=ERR_OK && e!=ERR_MEM && e!=ERR_BUF) fail(M3_TCP_CONNECTION);
    }
}
void m3_tcp_tick(uint32_t now)
{
    if(!result.started || result.stopped || result.done || result.error) return;
    result.elapsed_ms=now-started;
    if(crypto_failed) { fail(M3_TCP_CRYPTO); return; }
    if(result.elapsed_ms>=M3_TCP_SESSION_MS) { fail(M3_TCP_DEADLINE); return; }
    if(!result.accepted) { if(result.elapsed_ms>=M3_TCP_WAIT_MS) fail(M3_TCP_CLIENT_TIMEOUT); return; }
    pump_stream(); result.stream=stream.result;
    if(result.error) return;
    if(result.peer_fin && !pending && !stream.result.done) { fail(M3_TCP_EARLY_CLOSE); return; }
    if(connection && stream.result.done && result.acked==result.queued && result.peer_fin) {
        /* After success, tcp_close transfers remaining PCB lifetime to lwIP.
         * Never dereference it again; observe our port's active list for FIN ACK. */
        err_t e=tcp_close(connection);
        if(e==ERR_OK) { connection=NULL; result.closing=true; close_started=now; }
        else if(e!=ERR_MEM) fail(M3_TCP_CONNECTION);
    }
    if(result.closing) {
        if(!owns_active()) result.done=true;
        else if(now-close_started>=M3_TCP_CLOSE_MS) fail(M3_TCP_CLOSE_TIMEOUT);
    } else if(now-last_progress>=M3_TCP_IDLE_MS) fail(M3_TCP_IDLE);
}
void m3_tcp_stop(void)
{
    /* Pinned lwIP internal PCB lists: only this diagnostic owns TCP. Also clear
     * SYN_RCVD and LAST_ACK/TIME_WAIT PCBs no longer referenced by the callback
     * owner. No speculative pointer retention after tcp_close or error callback. */
    if(listener) { (void)tcp_close(listener); listener=NULL; }
    struct tcp_pcb **lists[]={&tcp_active_pcbs,&tcp_tw_pcbs,&tcp_bound_pcbs};
    for(unsigned i=0;i<3;++i) {
        struct tcp_pcb *p=*lists[i];
        while(p) {
            struct tcp_pcb *next=p->next;
            if(p->local_port==M3_TCP_PORT) {
                tcp_arg(p,NULL); tcp_err(p,NULL); tcp_recv(p,NULL); tcp_sent(p,NULL); tcp_poll(p,NULL,0);
                tcp_abort(p);
            }
            p=next;
        }
    }
    connection=NULL; discard_pending(); result.stream=stream.result;
    m3_stream_clear(&stream); m3_secret_clear(isn_secret,sizeof(isn_secret));
    seeded=false; result.secret_cleared=true;
    if(result.started) result.stopped=true;
}
const M3TcpResult *m3_tcp_result(void) { return &result; }
const char *m3_tcp_error_name(M3TcpError e)
{
    static const char *const n[]={"OK","INIT","CRYPTO","CLIENT_TIMEOUT","IDLE_TIMEOUT","DEADLINE",
        "PROTOCOL","CONNECTION","EARLY_CLOSE","CLOSE_TIMEOUT","RESOURCE"};
    return (unsigned)e<sizeof(n)/sizeof(*n) ? n[e]:"UNKNOWN";
}
