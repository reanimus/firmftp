/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "recovery.h"
void recovery_online(Recovery *r) {if(r) r->backoff=0;}
RecoveryStep recovery_next(Recovery *r,RadioError boot,WifiSessionError session,RadioError transport,bool clean)
{
 const RecoveryStep stop={RECOVERY_STOP,0};
 if(!r||!clean) return stop;
 bool scan=boot==RADIO_NO_NETWORKS||boot==RADIO_AP_NOT_FOUND;
 if(boot==RADIO_OK) scan=session==WIFI_DISCONNECTED||session==NET_IP_LOST||session==WIFI_NO_WPA2_AES_AP||
   session==WIFI_ASSOC_TIMEOUT||session==WIFI_DHCP_TIMEOUT||session==WIFI_EAPOL_TIMEOUT||
   session==WIFI_AUTH_TIMEOUT||session==WIFI_AUTH_FAILED||session==WIFI_GROUP_TIMEOUT;
 /* A stalled transport needs a full quiesce/bootstrap, not guessed credits.
  * Invalid firmware, protocol layouts and unsafe storage/hardware state stop. */
 bool reset=boot==RADIO_HTC_TIMEOUT||boot==RADIO_HTC_CREDITS||boot==RADIO_SCAN_TIMEOUT||boot==RADIO_WMI_TIMEOUT||
   boot==RADIO_SESSION_TIMEOUT||(boot==RADIO_OK&&(session==WIFI_CREDIT_TIMEOUT||
    (session==WIFI_TRANSPORT&&(transport==RADIO_HTC_TIMEOUT||transport==RADIO_HTC_CREDITS))));
 if(!scan&&!reset) return stop;
 uint32_t wait=r->backoff==0?1000:r->backoff==1?2000:5000;
 if(r->backoff<2)++r->backoff;
 if(scan)++r->retries;else ++r->restarts;
 return (RecoveryStep){scan?RECOVERY_RESCAN:RECOVERY_RESTART,wait};
}
