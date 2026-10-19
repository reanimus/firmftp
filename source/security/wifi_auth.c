/* SPDX-License-Identifier: GPL-3.0-or-later
 * Platform adapter only. WPA replay/MIC/key-data/rekey decisions are upstream. */
#include "ff_wpa_build.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "includes.h"
#include "common.h"
#include "rsn_supp/wpa.h"
#include "wifi_auth.h"
#include "ff_wpa_port.h"
#include "mbedtls/ctr_drbg.h"
#include "crypto/sha1.h"
#pragma GCC diagnostic pop
static WifiAuth *owner;
const uint8_t wifi_rsn_ie[22]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};
static void fail(WifiAuth *d) {d->failed=true;d->result.error=WIFI_AUTH_STATE;}
static void state_set(void *ctx,enum wpa_states state)
{WifiAuth *d=ctx;d->state=state;if(state==WPA_4WAY_HANDSHAKE) d->result.m1_seen=true;if(state==WPA_COMPLETED) {d->completed=true;d->result.keys_ready=true;d->result.m3_verified=true;}}
static enum wpa_states state_get(void *ctx) {return (enum wpa_states)((WifiAuth *)ctx)->state;}
static void deauthenticate(void *ctx,u16 reason) {(void)reason;fail(ctx);}
static void reconnect(void *ctx) {fail(ctx);} /* The service loop owns reconnection policy. */
static void *network_ctx(void *ctx) {return ctx;}
static int bssid(void *ctx,u8 *out) {memcpy(out,((WifiAuth *)ctx)->ap,6);return 0;}
static int beacon(void *ctx) {(void)ctx;return 0;} /* Actual AP IEs were installed before RX. */
static int mlme_protection(void *ctx,const u8 *addr,int protection,int type)
{(void)ctx;(void)addr;(void)protection;(void)type;return -1;} /* No native MLME operation; upstream treats it as optional. */
static void cancel_auth_timeout(void *ctx) {(void)ctx;} /* Outer independent 6s deadline owns authentication. */
static u8 *alloc_eapol(void *ctx,u8 type,const void *data,u16 n,size_t *bytes,void **pos)
{
 (void)ctx;if(n>508) return NULL;*bytes=n+4u;uint8_t *p=os_zalloc(*bytes);if(!p) return NULL;
 p[0]=2;p[1]=type;WPA_PUT_BE16(p+2,n);*pos=p+4;if(data) memcpy(p+4,data,n);return p;
}
static WifiAuthAction *allocate_action(WifiAuth *d,WifiActionKind kind)
{
 if(d->failed||d->action_count==8) {fail(d);return NULL;}
 WifiAuthAction *a=&d->actions[(d->action_head+d->action_count++)%8];memset(a,0,sizeof(*a));a->kind=kind;d->result.reply_pending=true;return a;
}
static int send_packet(void *ctx,const u8 *dest,u16 proto,const u8 *p,size_t n)
{
 WifiAuth *d=ctx;if(proto!=0x888e||memcmp(dest,d->ap,6)||n<4||n>512) {fail(d);return -1;}
 WifiAuthAction *a=allocate_action(d,WIFI_ACTION_TX);if(!a) return -1;
 a->bytes=(uint16_t)n;memcpy(a->data,p,n);++d->queued_tx;return 0;
}
static int set_key(void *ctx,int link,enum wpa_alg alg,const u8 *addr,int idx,int tx,const u8 *seq,size_t sn,const u8 *key,size_t kn,enum key_flag flags)
{
 WifiAuth *d=ctx;(void)tx;
 /* Upstream explicitly permits drivers to reject its optional RX-only
  * preinstallation, then requests ordinary RX/TX installation after M4. */
 if(flags==KEY_FLAG_PAIRWISE_NEXT) return -1;
 /* Current verified NWM profile: CCMP. Legacy cipher mapping is a separate
  * explicit profile validation, never inferred from generic Linux enum values. */
 if(link!=-1||alg!=WPA_ALG_CCMP||kn!=16||!key||sn>8||(!seq&&sn)||idx<0||idx>3||
    (flags!=KEY_FLAG_PAIRWISE_RX_TX&&flags!=KEY_FLAG_GROUP_RX)) {fail(d);return -1;}
 bool group=(flags&KEY_FLAG_GROUP)!=0;
 if(!group&&(!addr||memcmp(addr,d->ap,6)||idx!=0)) {fail(d);return -1;}
 WifiAuthAction *a=allocate_action(d,WIFI_ACTION_KEY);if(!a) return -1;
 a->group=group;a->bytes=51;a->data[0]=(uint8_t)idx;a->data[1]=4;a->data[2]=group?1:0;a->data[3]=16;
 if(seq) memcpy(a->data+4,seq,sn);
 memcpy(a->data+12,key,kn);a->data[44]=3;if(!group) memcpy(a->data+45,addr,6);
 ++d->queued_keys;return 0;
}
static int seed(void *ctx,unsigned char *out,size_t n)
{WifiAuth *d=ctx;if(n!=32||d->seed_used) return -1;d->seed_used=true;memcpy(out,d->secret.snonce,32);wifi_secret_clear(d->secret.snonce,32);return 0;}
static int generate(void *ctx,uint8_t *out,size_t n) {return mbedtls_ctr_drbg_random(ctx,out,n);}
static bool start(WifiAuth *d,const uint8_t mac[6],const uint8_t ap[6])
{
 if((owner&&owner!=d)||!d->secret.ap_rsn_bytes) return false;
 owner=d;
 memcpy(d->mac,mac,6);memcpy(d->ap,ap,6);
 if(!d->random) {
  mbedtls_ctr_drbg_context *rng=os_zalloc(sizeof(*rng));if(!rng) return false;
  d->rng=rng;mbedtls_ctr_drbg_init(rng);mbedtls_ctr_drbg_set_entropy_len(rng,32);
  static const uint8_t personal[]="firmftp upstream supplicant v1";
  if(mbedtls_ctr_drbg_set_nonce_len(rng,0)||mbedtls_ctr_drbg_seed(rng,seed,d,personal,sizeof(personal)-1)) return false;
  /* A new association obtains a fresh device seed. If this DRBG exhausts
   * its request budget, fail closed and reconnect for a new seed. Leave room
   * for the library counter increment before it requests reseeding. */
  mbedtls_ctr_drbg_set_reseed_interval(rng,INT32_MAX-1);d->random=generate;d->random_ctx=rng;
 }
 ff_wpa_set_random(d->random,d->random_ctx);
 struct wpa_sm_ctx *c=os_zalloc(sizeof(*c));if(!c) return false;
 c->ctx=d;c->msg_ctx=d;c->set_state=state_set;c->get_state=state_get;c->deauthenticate=deauthenticate;c->reconnect=reconnect;
 c->mlme_setprotection=mlme_protection;c->set_key=set_key;c->get_network_ctx=network_ctx;c->get_bssid=bssid;c->ether_send=send_packet;c->get_beacon_ie=beacon;c->cancel_auth_timeout=cancel_auth_timeout;c->alloc_eapol=alloc_eapol;
 struct wpa_sm *sm=wpa_sm_init(c);d->sm=sm;if(!sm) {os_free(c);return false;}
 struct rsn_supp_config conf={0};conf.network_ctx=d;conf.allowed_pairwise_cipher=WPA_CIPHER_CCMP;conf.disable_pmksa_caching=true;conf.wpa_deny_ptk0_rekey=1;
 wpa_sm_set_config(sm,&conf);wpa_sm_set_own_addr(sm,mac);
 wpa_sm_set_param(sm,WPA_PARAM_PROTO,WPA_PROTO_RSN);wpa_sm_set_param(sm,WPA_PARAM_PAIRWISE,WPA_CIPHER_CCMP);
 wpa_sm_set_param(sm,WPA_PARAM_GROUP,WPA_CIPHER_CCMP);wpa_sm_set_param(sm,WPA_PARAM_KEY_MGMT,WPA_KEY_MGMT_PSK);
 wpa_sm_set_param(sm,WPA_PARAM_RSN_ENABLED,1);wpa_sm_set_param(sm,WPA_PARAM_MFP,0);
 wpa_sm_set_pmk(sm,d->secret.pmk,32,NULL,NULL,0);wifi_secret_clear(d->secret.pmk,32);
 if(wpa_sm_set_assoc_wpa_ie(sm,wifi_rsn_ie,sizeof(wifi_rsn_ie))||wpa_sm_set_ap_rsn_ie(sm,d->secret.ap_rsn,d->secret.ap_rsn_bytes)||
    wpa_sm_set_ap_rsnxe(sm,d->secret.ap_rsnxe_bytes?d->secret.ap_rsnxe:NULL,d->secret.ap_rsnxe_bytes)) return false;
 wpa_sm_notify_assoc(sm,ap);d->state=WPA_ASSOCIATED;return true;
}
bool wifi_auth_init(WifiAuth *d,const uint8_t pmk[32],const uint8_t entropy_seed[32])
{
 if(!d||!pmk||!entropy_seed||owner) return false;
 memset(d,0,sizeof(*d));
 unsigned nonzero=0;for(unsigned i=0;i<32;++i) nonzero|=entropy_seed[i];if(!nonzero) return false;
 memcpy(d->secret.pmk,pmk,32);memcpy(d->secret.snonce,entropy_seed,32);d->result.initialized=true;return true;
}
bool wifi_auth_random_source(WifiAuth *d,int (*fn)(void *,uint8_t *,size_t),void *ctx)
{if(!d||!d->result.initialized||d->sm||!fn) return false;d->random=fn;d->random_ctx=ctx;return true;}
bool wifi_auth_set_ap(WifiAuth *d,const uint8_t *rsn,size_t n,const uint8_t *xe,size_t xn)
{
 if(!d||!d->result.initialized||d->sm||!rsn||n>257||n<2||xn>18||(!xe&&xn)) return false;
 memcpy(d->secret.ap_rsn,rsn,n);d->secret.ap_rsn_bytes=(uint16_t)n;
 if(xn) memcpy(d->secret.ap_rsnxe,xe,xn);
 d->secret.ap_rsnxe_bytes=(uint16_t)xn;d->result.full_handshake=true;return true;
}
static void process(WifiAuth *d,const uint8_t *p,size_t n)
{
 ff_wpa_set_random(d->random,d->random_ctx);
 if(wpa_sm_rx_eapol(d->sm,d->ap,p,n,FRAME_ENCRYPTION_UNKNOWN)<=0) ++d->dropped;
 /* No local parsing, key derivation, replay policy or MIC decision. */
}
WifiAuthError wifi_auth_receive(WifiAuth *d,const uint8_t *p,size_t n,const uint8_t mac[6],const uint8_t ap[6])
{
 if(!d||!p||!mac||!ap||!d->result.initialized) return WIFI_AUTH_ARGUMENT;
 if(d->failed) return d->result.error;
 if(n>512) {++d->dropped;return WIFI_AUTH_OK;}
 if(!d->sm&&!start(d,mac,ap)) {fail(d);return d->result.error;}
 if(memcmp(mac,d->mac,6)||memcmp(ap,d->ap,6)) return WIFI_AUTH_ARGUMENT;
 if(d->action_count) {
  if(d->rx_count==4) {fail(d);return d->result.error;}
  unsigned i=(d->rx_head+d->rx_count++)%4;d->rx[i].bytes=(uint16_t)n;memcpy(d->rx[i].data,p,n);
 } else process(d,p,n);
 return d->result.error;
}
const WifiAuthAction *wifi_auth_action(const WifiAuth *d) {return d&&d->action_count?&d->actions[d->action_head]:NULL;}
void wifi_auth_action_done(WifiAuth *d)
{
 if(!d||!d->action_count||d->failed) return;
 WifiAuthAction *a=&d->actions[d->action_head];
 if(a->kind==WIFI_ACTION_KEY) {if(d->result.key_mask==3) ++d->result.group_keys_submitted;d->result.key_mask|=a->group?2:1;}
 else if(a->bytes>=7) {uint16_t flags=WPA_GET_BE16(a->data+5);if(!(flags&WPA_KEY_INFO_KEY_TYPE)) ++d->result.group2_submitted;else if(flags&WPA_KEY_INFO_SECURE) ++d->result.m4_submitted;else ++d->result.m2_submitted;}
 wifi_secret_clear(a,sizeof(*a));d->action_head=(d->action_head+1)%8;--d->action_count;
 if(!d->action_count&&d->rx_count) {unsigned i=d->rx_head;process(d,d->rx[i].data,d->rx[i].bytes);wifi_secret_clear(&d->rx[i],sizeof(d->rx[i]));d->rx_head=(i+1)%4;--d->rx_count;}
 d->result.reply_pending=d->action_count!=0;
}
bool wifi_auth_ready(const WifiAuth *d) {return d&&d->result.initialized&&d->completed&&!d->failed&&!d->action_count&&!d->rx_count&&d->result.key_mask==3;}
void wifi_auth_tick(WifiAuth *d,uint32_t ms)
{ff_wpa_clock(ms);if(d&&d->sm&&!d->failed&&!d->action_count) {ff_wpa_set_random(d->random,d->random_ctx);ff_wpa_run_timers();if(!d->failed&&!d->action_count&&d->rx_count) {unsigned i=d->rx_head;process(d,d->rx[i].data,d->rx[i].bytes);wifi_secret_clear(&d->rx[i],sizeof(d->rx[i]));d->rx_head=(i+1)%4;--d->rx_count;}}}
void wifi_auth_clear(WifiAuth *d)
{
 if(!d) return;
 if(owner==d&&d->sm) {wpa_sm_deinit(d->sm);d->sm=NULL;}
 if(owner==d&&d->rng) {mbedtls_ctr_drbg_free(d->rng);os_free(d->rng);d->rng=NULL;}
 if(owner==d) {owner=NULL;ff_wpa_set_random(NULL,NULL);ff_wpa_cancel_timers();}
 wifi_secret_clear(&d->secret,sizeof(d->secret));wifi_secret_clear(d->actions,sizeof(d->actions));wifi_secret_clear(d->rx,sizeof(d->rx));
 memset(d->mac,0,6);memset(d->ap,0,6);d->action_count=d->rx_count=0;d->random=NULL;d->random_ctx=NULL;d->sm=d->rng=NULL;d->result.initialized=false;d->result.reply_pending=false;
}
const char *wifi_auth_error_name(WifiAuthError e)
{static const char *names[]={"OK","ARGUMENT","FORMAT","STATE","REPLAY","NONCE_CHANGED","RETRY_LIMIT","CRYPTO","MIC","UNWRAP","KEYDATA","RSN_MISMATCH","REKEY_UNSUPPORTED","GTK_REUSE","GROUP_LIMIT"};return (unsigned)e<sizeof(names)/sizeof(*names)?names[e]:"UNKNOWN";}
