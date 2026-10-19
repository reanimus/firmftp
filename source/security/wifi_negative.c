/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wifi_session.h"
#include <string.h>

bool wifi_absent_config(WifiConfig *out,const WifiConfig *configured)
{
    if(!out || out==configured) return false;
    memset(out,0,sizeof(*out));
    if(!configured || !configured->ssid_length || configured->ssid_length>32) return false;
    static const uint8_t absent[]="firmftp-M3-absent-network-test-1";
    _Static_assert(sizeof(absent)-1==32,"Absent SSID length");
    out->allow_log_write=configured->allow_log_write; out->ssid_length=32;
    memcpy(out->ssid,absent,32);
    /* A coincidentally identical configured name still gets a different test
     * target. Any over-the-air match remains a failed experiment, never a
     * reason to authenticate or to manufacture a no-AP result. */
    if(configured->ssid_length==32 && !memcmp(configured->ssid,out->ssid,32)) out->ssid[31]='2';
    return true;
}
bool wifi_absent_rejected(const RadioResult *scan,const WifiSession *known)
{
    if(!scan || !known) return false;
    const WifiSessionResult *r=&known->result;
    return scan->error==RADIO_AP_NOT_FOUND && scan->stage==RADIO_SCAN_COMPLETE &&
           scan->verified_blobs==4 && scan->htc_ready && scan->wmi_ready && scan->channels_ready &&
           scan->scan_done && !scan->scan_status && scan->channel_count && scan->channel_count<=RADIO_CHANNELS &&
           scan->ap_count && scan->ap_count<=RADIO_AP_MAX && scan->bss_events && !scan->target_count &&
           r->mac_seen && r->profile_known && r->selected && r->security_compatible && r->bss_matches &&
           !known->auth && !known->dhcp_probe && !known->tcp_probe && !known->auth_rejection_probe &&
           !r->error && !r->associated && !r->eapol_m1 && !r->last_command && !r->control_frames && !r->data_frames &&
           !r->data_tx_frames && !r->data_tx_bytes && !r->keys_submitted && !r->sync_submitted;
}

bool wifi_bad_pmk_init(WifiSession *d,const uint8_t pmk[32],const uint8_t nonce[32])
{
    if(!d || !d->auth) return false;
    wifi_auth_clear(d->auth); d->auth_rejection_probe=false;
    d->result.bad_pmk_substituted=false;
    d->dhcp_probe=d->tcp_probe=false;
    if(!pmk || !nonce) return false;
    unsigned original=0; for(unsigned i=0;i<32;++i) original|=pmk[i];
    if(!original) return false;
    uint8_t wrong[32]; memcpy(wrong,pmk,32); wrong[0]^=1;
    unsigned nonzero=0; for(unsigned i=0;i<32;++i) nonzero|=wrong[i];
    if(!nonzero) wrong[0]=2; /* Preserve a nonzero, provably different PMK. */
    bool ok=wifi_auth_init(d->auth,wrong,nonce);
    wifi_secret_clear(wrong,sizeof(wrong));
    d->auth_rejection_probe=ok;
    d->result.bad_pmk_substituted=ok; return ok;
}
bool wifi_bad_pmk_rejected(const WifiSession *d)
{
    if(!d || !d->auth || !d->auth_rejection_probe || !d->result.bad_pmk_substituted) return false;
    const WifiSessionResult *r=&d->result; const WifiAuthResult *a=&d->auth->result;
    if(!r->associated || !r->eapol_m1 || !a->m2_submitted || a->m3_verified ||
       a->m4_submitted || a->keys_ready || a->key_mask || r->keys_submitted || r->sync_submitted) return false;
    /* Only observed authentication failures qualify. Never relabel absent AP,
     * cancellation, framing/transport failure or a successful MIC as a pass.
     * A timeout on a normal run does not identify an incorrect password. */
    return r->error==WIFI_AUTH_TIMEOUT || (r->error==WIFI_DISCONNECTED && r->disconnect_valid) ||
           (r->error==WIFI_AUTH_FAILED && (a->error==WIFI_AUTH_MIC || a->error==WIFI_AUTH_RETRY_LIMIT ||
                                       a->error==WIFI_AUTH_NONCE_CHANGED));
}
