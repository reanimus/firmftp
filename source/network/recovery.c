/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "recovery.h"
void recovery_online(Recovery *r) {if(r) r->backoff=0;}
RecoveryStep recovery_next(Recovery *r,M2Error boot,M3Error session,M2Error transport,bool clean)
{
 const RecoveryStep stop={RECOVERY_STOP,0};
 if(!r||!clean) return stop;
 bool scan=boot==M2_NO_NETWORKS||boot==M2_AP_NOT_FOUND;
 if(boot==M2_OK) scan=session==M3_DISCONNECTED||session==M3_IP_LOST||session==M3_NO_WPA2_AES_AP||
   session==M3_ASSOC_TIMEOUT||session==M3_DHCP_TIMEOUT||session==M3_EAPOL_TIMEOUT||
   session==M3_AUTH_TIMEOUT||session==M3_AUTH_FAILED||session==M3_GROUP_TIMEOUT;
 /* A stalled transport needs a full quiesce/bootstrap, not guessed credits.
  * Invalid firmware, protocol layouts and unsafe storage/hardware state stop. */
 bool reset=boot==M2_HTC_TIMEOUT||boot==M2_HTC_CREDITS||boot==M2_SCAN_TIMEOUT||boot==M2_WMI_TIMEOUT||
   boot==M2_SESSION_TIMEOUT||(boot==M2_OK&&(session==M3_CREDIT_TIMEOUT||
    (session==M3_TRANSPORT&&(transport==M2_HTC_TIMEOUT||transport==M2_HTC_CREDITS))));
 if(!scan&&!reset) return stop;
 uint32_t wait=r->backoff==0?1000:r->backoff==1?2000:5000;
 if(r->backoff<2)++r->backoff;
 if(scan)++r->retries;else ++r->restarts;
 return (RecoveryStep){scan?RECOVERY_RESCAN:RECOVERY_RESTART,wait};
}
