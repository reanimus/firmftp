/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "net_ip.h"
#include <string.h>

static const uint8_t snap[6] = {0xaa, 0xaa, 3, 0, 0, 0};
NetFrameCheck net_nwm_frame(const uint8_t *p,
                            size_t n,
                            NetFrameInfo *frame_info) {
  if (!frame_info) {
    return NET_FRAME_ARGUMENT;
  }
  memset(frame_info, 0, sizeof(*frame_info));
  if (!p) {
    return frame_info->check = NET_FRAME_ARGUMENT;
  }
  if (n < 19) {
    return frame_info->check = NET_FRAME_SIZE;
  }
  if (n > NET_NWM_MAX) {
    // Preserve public size evidence even when an envelope is too large.
    frame_info->declared = (uint16_t)((uint16_t)p[14] << 8 | p[15]);
    frame_info->available =
        n - 16 > UINT16_MAX ? UINT16_MAX : (uint16_t)(n - 16);
    frame_info->length_present = true;
    return frame_info->check = NET_FRAME_SIZE;
  }
  if (p[1] & 0xc3) {
    return frame_info->check = NET_FRAME_HEADER;
  }
  frame_info->declared = (uint16_t)((uint16_t)p[14] << 8 | p[15]);
  frame_info->available = (uint16_t)(n - 16);
  frame_info->length_present = true;
  if (frame_info->declared < 3 || frame_info->declared > NET_IP_MTU + 8u) {
    return frame_info->check = NET_FRAME_LENGTH;
  }
  if (frame_info->declared > frame_info->available) {
    return frame_info->check = NET_FRAME_TRUNCATED;
  }
  frame_info->llc_snap = memcmp(p + 16, snap, 3) == 0;
  if (frame_info->llc_snap && frame_info->declared < 8) {
    return frame_info->check = NET_FRAME_LENGTH;
  }
  if (frame_info->declared != frame_info->available) {
    // RFC1042 frame/MAC discussion: padding meets Ethernet minimum size,
    // outside the declared data. 64 with FCS means 60 without, + NWM2.
    // Host-tested support; M3-004's hardware failure was instead SNAP.
    if (n != 62 || frame_info->declared >= 46) {
      return frame_info->check = NET_FRAME_EXTENT;
    }
    frame_info->padding =
        (uint8_t)(frame_info->available - frame_info->declared);
    for (size_t at = 16 + frame_info->declared; at < n; ++at) {
      if (p[at]) {
        return frame_info->check = NET_FRAME_PADDING;
      }
    }
  }
  // Envelope bounds precede protocol dispatch. RFC1042 identifies our
  // protocol by LLC AA/AA/03 + OUI000000; other LLC/OUI is not IP/EAPOL.
  // M3-004 proved a SNAP mismatch, not a particular unrelated protocol.
  if (!frame_info->llc_snap) {
    return frame_info->check = NET_FRAME_SNAP;
  }
  if (memcmp(p + 19, snap + 3, 3)) {
    return frame_info->check = NET_FRAME_SNAP;
  }
  frame_info->snap_valid = true;
  frame_info->ethertype = (uint16_t)((uint16_t)p[22] << 8 | p[23]);
  return frame_info->check = NET_FRAME_OK;
}

const char *net_frame_check_name(NetFrameCheck check) {
  static const char *const names[] = {"OK",
                                      "ARGUMENT",
                                      "SIZE",
                                      "HEADER",
                                      "LENGTH",
                                      "TRUNCATED",
                                      "SNAP",
                                      "EXTENT",
                                      "PADDING"};
  return (unsigned)check < sizeof(names) / sizeof(*names) ? names[check]
                                                          : "UNKNOWN";
}

bool net_eth_to_nwm(const uint8_t *p, size_t n, uint8_t *out, size_t *size) {
  if (!size) {
    return false;
  }
  size_t cap = *size;
  *size = 0;
  if (!p || !out || n < 14 || n > NET_ETH_MAX || cap < n + 10 ||
      !(p[12] == 8 && (p[13] == 0 || p[13] == 6))) {
    return false;
  }
  out[0] = out[1] = 0;
  memcpy(out + 2, p, 12);
  size_t length = n - 14 + 8;
  out[14] = (uint8_t)(length >> 8);
  out[15] = (uint8_t)length;
  memcpy(out + 16, snap, 6);
  memcpy(out + 22, p + 12, n - 12);
  *size = n + 10;
  return true;
}

bool net_nwm_to_eth(const uint8_t *p, size_t n, uint8_t *out, size_t *size) {
  if (!size) {
    return false;
  }
  size_t cap = *size;
  *size = 0;
  NetFrameInfo f;
  if (!out || net_nwm_frame(p, n, &f) || cap < (size_t)f.declared + 6 ||
      !(f.ethertype == 0x800 || f.ethertype == 0x806)) {
    return false;
  }
  memcpy(out, p + 2, 12);
  memcpy(out + 12, p + 22, f.declared - 6u);
  *size = f.declared + 6u;
  return true; /* Padding never enters lwIP. */
}
