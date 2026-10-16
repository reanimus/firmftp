/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "recovery.h"
#include <assert.h>
#include <stdio.h>
static RecoveryStep loss(Recovery *r) {return recovery_next(r,M2_OK,M3_DISCONNECTED,M2_OK,true);}
int main(void)
{
 Recovery r={0};
 /* Initial AP absence and a later outage share the same unbounded policy. */
 for(unsigned i=0;i<100000;++i) {
  RecoveryStep step=recovery_next(&r,i&1?M2_AP_NOT_FOUND:M2_NO_NETWORKS,M3_OK,M2_OK,true);
  assert(step.action==RECOVERY_RESCAN&&step.wait_ms==(i==0?1000u:i==1?2000u:5000u));
 }
 recovery_online(&r);assert(loss(&r).wait_ms==1000&&r.retries==100001);
 for(unsigned i=0;i<1000;++i) assert(recovery_next(&r,M2_SCAN_TIMEOUT,M3_OK,M2_OK,true).action==RECOVERY_RESTART);
 assert(r.restarts==1000&&r.backoff==2);
 for(unsigned e=0;e<=M3_UNEXPECTED_AUTH;++e) {
  r=(Recovery){0};RecoveryStep s=recovery_next(&r,M2_OK,(M3Error)e,M2_OK,true);
  bool scan=e==M3_DISCONNECTED||e==M3_IP_LOST||e==M3_NO_WPA2_AES_AP||e==M3_ASSOC_TIMEOUT||e==M3_DHCP_TIMEOUT||
    e==M3_EAPOL_TIMEOUT||e==M3_AUTH_TIMEOUT||e==M3_AUTH_FAILED||e==M3_GROUP_TIMEOUT;
  assert(s.action==(scan?RECOVERY_RESCAN:e==M3_CREDIT_TIMEOUT?RECOVERY_RESTART:RECOVERY_STOP));
 }
 r=(Recovery){0};assert(recovery_next(&r,M2_OK,M3_IP_LOST,M2_OK,false).action==RECOVERY_STOP);
 assert(recovery_next(&r,M2_FIRMWARE_HASH,M3_IP_LOST,M2_OK,true).action==RECOVERY_STOP);
 assert(recovery_next(&r,M2_OK,M3_TRANSPORT,M2_HTC_FORMAT,true).action==RECOVERY_STOP);
 assert(!r.retries&&!r.restarts);
 assert(recovery_next(&r,M2_OK,M3_TRANSPORT,M2_HTC_TIMEOUT,true).action==RECOVERY_RESTART);
 r.retries=UINT32_MAX;assert(loss(&r).action==RECOVERY_RESCAN&&r.retries==(uint64_t)UINT32_MAX+1);
 puts("Recovery: startup absence, 100000 rescans, repeated resets, bounded backoff, safe cleanup/error classification passed");
}
