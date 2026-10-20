/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "recovery.h"

void recovery_online(Recovery *recovery) {
  if (recovery) {
    recovery->backoff = 0;
  }
}

RecoveryStep recovery_next(Recovery *recovery,
                           RadioError boot,
                           WifiSessionError session,
                           RadioError transport,
                           bool clean) {
  const RecoveryStep stop = {RECOVERY_STOP, 0};
  if (!recovery || !clean) {
    return stop;
  }
  if (boot == RADIO_OK && session == WIFI_TKIP_MIC_FAILURE) {
    ++recovery->retries;
    // Conservatively stop for 60 seconds after even one MIC error. The hold
    // belongs to outer recovery so resetting association/auth cannot bypass it.
    return (RecoveryStep){RECOVERY_RESCAN, 60000};
  }
  bool retry_scan = boot == RADIO_NO_NETWORKS || boot == RADIO_AP_NOT_FOUND;
  if (boot == RADIO_OK) {
    retry_scan = session == WIFI_DISCONNECTED || session == NET_IP_LOST ||
                 session == WIFI_NO_WPA2_AES_AP ||
                 session == WIFI_ASSOC_TIMEOUT ||
                 session == WIFI_DHCP_TIMEOUT || session == NET_IP_CONFLICT ||
                 session == NET_IP_TIMEOUT || session == WIFI_EAPOL_TIMEOUT ||
                 session == WIFI_AUTH_TIMEOUT || session == WIFI_AUTH_FAILED ||
                 session == WIFI_GROUP_TIMEOUT;
  }
  // A stalled transport needs a full quiesce/bootstrap, not guessed credits.
  // Invalid firmware, protocol layouts and unsafe storage/hardware state stop.
  bool restart_radio =
      boot == RADIO_HTC_TIMEOUT || boot == RADIO_HTC_CREDITS ||
      boot == RADIO_SCAN_TIMEOUT || boot == RADIO_WMI_TIMEOUT ||
      boot == RADIO_SESSION_TIMEOUT ||
      (boot == RADIO_OK &&
       (session == WIFI_CREDIT_TIMEOUT ||
        (session == WIFI_TRANSPORT &&
         (transport == RADIO_HTC_TIMEOUT || transport == RADIO_HTC_CREDITS))));
  if (!retry_scan && !restart_radio) {
    return stop;
  }
  uint32_t retry_delay_ms = recovery->backoff == 0   ? 1000
                            : recovery->backoff == 1 ? 2000
                                                     : 5000;
  if (recovery->backoff < 2) {
    ++recovery->backoff;
  }
  if (retry_scan) {
    ++recovery->retries;
  } else {
    ++recovery->restarts;
  }
  return (RecoveryStep){retry_scan ? RECOVERY_RESCAN : RECOVERY_RESTART,
                        retry_delay_ms};
}

bool recovery_owners_drained(bool served,
                             const FtpResult *ftp,
                             const NetIpResult *ip,
                             size_t auth_heap_bytes,
                             bool storage_safe) {
  return ftp && ip && storage_safe && !auth_heap_bytes && !ftp->running &&
         !ftp->session && (!served || ftp->stopped) && !ip->mem_used &&
         !ip->pbuf_used && !ip->tcp_used && !ip->tcp_listen_used &&
         !ip->tcp_seg_used;
}
