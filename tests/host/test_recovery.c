/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "recovery.h"
#include <assert.h>
#include <stdio.h>

static RecoveryStep loss(Recovery *r) {
  return recovery_next(r, RADIO_OK, WIFI_DISCONNECTED, RADIO_OK, true);
}

static void cleanup_policy(void) {
  Recovery recovery = {0};
  NetIpResult ip = {0};
  FtpResult ftp = {.stopped = true, .io_errors = 3, .retained_temps = 1};
  // A historical write/publish failure must not prevent a later AP recovery
  // if the real owners have all drained. A retained disk file is not a handle.
  assert(recovery_owners_drained(true, &ftp, &ip, 0, true));
  assert(recovery_next(&recovery,
                       RADIO_OK,
                       NET_IP_LOST,
                       RADIO_OK,
                       recovery_owners_drained(true, &ftp, &ip, 0, true))
             .action == RECOVERY_RESCAN);
  assert(!recovery_owners_drained(true, &ftp, &ip, 0, false));
  assert(!recovery_owners_drained(true, &ftp, &ip, 1, true));
  assert(!recovery_owners_drained(true, NULL, &ip, 0, true));
  assert(!recovery_owners_drained(true, &ftp, NULL, 0, true));
  ftp.stopped = false;
  assert(!recovery_owners_drained(true, &ftp, &ip, 0, true));
  assert(recovery_owners_drained(false, &ftp, &ip, 0, true));
  ftp.stopped = true;
  ftp.running = true;
  assert(!recovery_owners_drained(true, &ftp, &ip, 0, true));
  ftp.running = false;
  ftp.session = true;
  assert(!recovery_owners_drained(true, &ftp, &ip, 0, true));
  ftp.session = false;
  for (unsigned resource = 0; resource < 5; ++resource) {
    ip = (NetIpResult){0};
    switch (resource) {
      case 0:
        ip.mem_used = 1;
        break;
      case 1:
        ip.pbuf_used = 1;
        break;
      case 2:
        ip.tcp_used = 1;
        break;
      case 3:
        ip.tcp_listen_used = 1;
        break;
      case 4:
        ip.tcp_seg_used = 1;
        break;
    }
    assert(!recovery_owners_drained(true, &ftp, &ip, 0, true));
  }
}

int main(void) {
  cleanup_policy();
  Recovery r = {0};
  // Initial AP absence and a later outage share the same unbounded policy.
  for (unsigned i = 0; i < 100000; ++i) {
    RecoveryStep step =
        recovery_next(&r,
                      i & 1 ? RADIO_AP_NOT_FOUND : RADIO_NO_NETWORKS,
                      WIFI_OK,
                      RADIO_OK,
                      true);
    assert(step.action == RECOVERY_RESCAN &&
           step.wait_ms == (i == 0   ? 1000u
                            : i == 1 ? 2000u
                                     : 5000u));
  }
  recovery_online(&r);
  assert(loss(&r).wait_ms == 1000 && r.retries == 100001);
  for (unsigned i = 0; i < 1000; ++i) {
    assert(
        recovery_next(&r, RADIO_SCAN_TIMEOUT, WIFI_OK, RADIO_OK, true).action ==
        RECOVERY_RESTART);
  }
  assert(r.restarts == 1000 && r.backoff == 2);
  for (unsigned e = 0; e <= NET_IP_TIMEOUT; ++e) {
    r = (Recovery){0};
    RecoveryStep s =
        recovery_next(&r, RADIO_OK, (WifiSessionError)e, RADIO_OK, true);
    bool scan = e == WIFI_DISCONNECTED || e == NET_IP_LOST ||
                e == WIFI_NO_WPA2_AES_AP || e == WIFI_ASSOC_TIMEOUT ||
                e == WIFI_DHCP_TIMEOUT || e == NET_IP_CONFLICT ||
                e == NET_IP_TIMEOUT || e == WIFI_EAPOL_TIMEOUT ||
                e == WIFI_AUTH_TIMEOUT || e == WIFI_AUTH_FAILED ||
                e == WIFI_GROUP_TIMEOUT;
    assert(s.action == (scan                       ? RECOVERY_RESCAN
                        : e == WIFI_CREDIT_TIMEOUT ? RECOVERY_RESTART
                                                   : RECOVERY_STOP));
  }
  r = (Recovery){0};
  assert(recovery_next(&r, RADIO_OK, NET_IP_LOST, RADIO_OK, false).action ==
         RECOVERY_STOP);
  assert(recovery_next(&r, RADIO_FIRMWARE_HASH, NET_IP_LOST, RADIO_OK, true)
             .action == RECOVERY_STOP);
  assert(recovery_next(&r, RADIO_OK, WIFI_TRANSPORT, RADIO_HTC_FORMAT, true)
             .action == RECOVERY_STOP);
  assert(!r.retries && !r.restarts);
  assert(recovery_next(&r, RADIO_OK, WIFI_TRANSPORT, RADIO_HTC_TIMEOUT, true)
             .action == RECOVERY_RESTART);
  RecoveryStep mic =
      recovery_next(&r, RADIO_OK, WIFI_TKIP_MIC_FAILURE, RADIO_IO, true);
  assert(mic.action == RECOVERY_RESCAN && mic.wait_ms == 60000);
  assert(recovery_next(&r, RADIO_OK, WIFI_TKIP_MIC_FAILURE, RADIO_OK, false)
             .action == RECOVERY_STOP);
  r.retries = UINT32_MAX;
  assert(loss(&r).action == RECOVERY_RESCAN &&
         r.retries == (uint64_t)UINT32_MAX + 1);
  puts(
      "Recovery: startup absence, 100000 rescans, repeated resets, bounded "
      "backoff, safe cleanup/error classification passed");
}
