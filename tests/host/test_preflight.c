/* SPDX-License-Identifier: GPL-3.0-only */
#include "wifi_session.h"
#include "saved_networks.h"
#include "legacy_config.h"
#include "auth_vectors.h"
#include "key_vectors.h"
#include "group_vectors.h"
#include "legacy_vectors.h"
#include "net_ip.h"
#include "ip_fixtures.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Synthetic protocol fixtures, not captures or proof of hardware compatibility.
static const uint8_t mac[6] = {2, 1, 2, 3, 4, 5}, ap[6] = {2, 6, 7, 8, 9, 10};
static const uint8_t rsn[] = {1,   0, 0, 15, 172, 4,  1,   0, 0,   15,
                              172, 4, 1, 0,  0,   15, 172, 2, 128, 0};
static void le16(uint8_t *p, uint16_t n) {
  p[0] = (uint8_t)n;
  p[1] = (uint8_t)(n >> 8);
}

static void be16(uint8_t *p, uint16_t n) {
  p[0] = (uint8_t)(n >> 8);
  p[1] = (uint8_t)n;
}

static bool cleared(const void *p, size_t n) {
  const uint8_t *b = p;
  for (size_t i = 0; i < n; ++i) {
    if (b[i]) {
      return false;
    }
  }
  return true;
}

static int fixed_random(void *ctx, uint8_t *out, size_t n) {
  (void)ctx;
  assert(n == 32);
  memcpy(out, vector_snonce, n);
  return 0;
}

static bool init_auth(WifiAuth *a, const uint8_t *pmk) {
  return wifi_auth_init(a, pmk) &&
         wifi_auth_random_source(a, fixed_random, NULL);
}

static void ready(WifiSession *d) {
  uint8_t p[18] = {1, 16};
  memcpy(p + 2, mac, 6);
  p[8] = 2;
  p[10] = 0xeb;
  p[13] = 0x23;
  p[14] = 2;
  p[16] = 3;
  wifi_observe_scan(d, p, sizeof(p));
  assert(d->result.mac_seen && d->result.profile_known);
}

static size_t beacon(uint8_t *p, const uint8_t *ie, size_t n) {
  memset(p, 0, 128);
  le16(p, 0x1004);
  le16(p + 2, 2412);
  p[4] = 1;
  le16(p + 6, (uint16_t)-42);
  memcpy(p + 8, ap, 6);
  p[28] = 16;
  p[30] = 0;
  p[31] = 3;
  memcpy(p + 32, "AP!", 3);
  p[35] = 48;
  p[36] = (uint8_t)n;
  memcpy(p + 37, ie, n);
  return n + 37;
}

static size_t association(uint8_t *p) {
  memset(p, 0, 128);
  le16(p, 0x1002);
  le16(p + 2, 2412);
  memcpy(p + 4, ap, 6);
  p[14] = 1;
  p[19] = 4;
  p[20] = 6; /* Fixed request/response fields, empty IEs. */
  return 31;
}

static size_t message1(uint8_t *p) {
  memset(p, 0, 256);
  memcpy(p + 2, mac, 6);
  memcpy(p + 8, ap, 6);
  be16(p + 14, 107);
  memcpy(p + 16, (const uint8_t[]){170, 170, 3, 0, 0, 0, 136, 142}, 8);
  uint8_t *e = p + 24;
  e[0] = 2;
  e[1] = 3;
  be16(e + 2, 95);
  e[4] = 2;
  be16(e + 5, 0x8a);
  be16(e + 7, 16);
  e[16] = 1;
  e[17] = 0x55;
  return 123;
}

static WifiConfig config(void) {
  WifiConfig c = {.ssid_length = 3};
  memcpy(c.ssid, "AP!", 3);
  return c;
}

static void selected(WifiSession *d, const WifiConfig *c) {
  uint8_t b[128];
  wifi_prepare(d, c);
  ready(d);
  wifi_observe_scan(d, b, beacon(b, rsn, sizeof(rsn)));
  assert(d->result.selected && d->result.security_compatible &&
         d->result.selected_frequency == 2412);
}

static void rsn_tests(void) {
  WifiRsn r;
  uint8_t b[64];
  memcpy(b, rsn, sizeof(rsn));
  assert(wifi_rsn_parse(rsn, sizeof(rsn), &r) && r.valid && r.psk &&
         r.ccmp_group && r.ccmp_pairwise && r.mfpc && !r.mfpr);
  assert(wifi_rsn_parse(rsn, 18, &r)); /* Capabilities may be absent. */
  for (size_t n = 0; n < 20; ++n) {
    if (n != 18) {
      assert(!wifi_rsn_parse(rsn, n, &r) && !r.valid);
    }
  }
  b[6] = 255;
  assert(!wifi_rsn_parse(b, 20, &r));
  b[6] = 0;
  assert(!wifi_rsn_parse(b, 20, &r));
  memcpy(b, rsn, 20);
  b[12] = 0;
  assert(!wifi_rsn_parse(b, 20, &r));
  memcpy(b, rsn, 20);
  b[18] = 64;
  assert(!wifi_rsn_parse(b, 20, &r));
  b[18] = 192;
  assert(wifi_rsn_parse(b, 20, &r) && r.mfpr);
  memcpy(b, rsn, 20);
  b[20] = b[21] = 0;
  memcpy(b + 22, (uint8_t[]){0, 15, 172, 6}, 4);
  assert(wifi_rsn_parse(b, 26, &r));
  assert(!wifi_rsn_parse(b, 25, &r));
  b[20] = 1;
  assert(!wifi_rsn_parse(b, 26, &r));
  memset(b + 22, 0, 16);
  assert(wifi_rsn_parse(b, 38, &r));
  assert(!wifi_rsn_parse(NULL, 20, &r));
  assert(!wifi_rsn_parse(rsn, 20, NULL));
}

static void selection_tests(void) {
  WifiConfig c = config();
  WifiSession d;
  uint8_t b[128], s[20];
  selected(&d, &c);
  size_t n = beacon(b, rsn, 20);
  le16(b + 6, (uint16_t)-30);
  b[13] = 11;
  le16(b + 2, 2462);
  wifi_observe_scan(&d, b, n);
  assert(d.result.selected_frequency == 2462 && d.bssid[5] == 11 &&
         d.result.eligible_events == 2);
  le16(b + 6, (uint16_t)-50);
  b[13] = 12;
  wifi_observe_scan(&d, b, n);
  assert(d.bssid[5] == 11); /* Never move to a weaker match. */
  for (unsigned mode = 0; mode < 5; ++mode) {
    wifi_prepare(&d, &c);
    memcpy(s, rsn, 20);
    if (mode == 0) {
      s[17] = 8; /* SAE only. */
    }
    if (mode == 1) {
      s[18] = 192; /* Mandatory PMF. */
    }
    if (mode == 2) {
      s[5] = 2; /* TKIP group. */
    }
    if (mode == 3) {
      s[11] = 2; /* TKIP pairwise. */
    }
    n = beacon(b, s, 20);
    if (mode == 4) {
      b[28] = 0;
    }
    wifi_observe_scan(&d, b, n);
    assert(!d.result.selected && d.result.unsupported_security == 1);
  }
  wifi_prepare(&d, &c);
  n = beacon(b, rsn, 19);
  wifi_observe_scan(&d, b, n);
  assert(d.result.malformed_rsn == 1 && !d.result.selected);
  wifi_prepare(&d, &c);
  n = beacon(b, key_mixed_ap_rsn + 2, sizeof(key_mixed_ap_rsn) - 2);
  memcpy(b + n, key_rsnxe, sizeof(key_rsnxe));
  n += sizeof(key_rsnxe);
  wifi_observe_scan(&d, b, n);
  assert(d.result.selected && d.ap_rsn_bytes == sizeof(key_mixed_ap_rsn) &&
         d.ap_rsnxe_bytes == sizeof(key_rsnxe));
  assert(!memcmp(d.ap_rsn, key_mixed_ap_rsn, d.ap_rsn_bytes) &&
         !memcmp(d.ap_rsnxe, key_rsnxe, d.ap_rsnxe_bytes));
  wifi_prepare(&d, &c);
  b[n - 1] = 0x21;
  wifi_observe_scan(&d, b, n);
  assert(!d.result.selected);
  b[n - 1] = 0x20;
  memcpy(b + n, key_rsnxe, sizeof(key_rsnxe));
  n += sizeof(key_rsnxe);
  wifi_observe_scan(&d, b, n);
  assert(!d.result.selected); /* Duplicate RSNXE. */
  wifi_prepare(&d, &c);
  n = beacon(b, rsn, 20);
  b[32] = 'X';
  wifi_observe_scan(&d, b, n);
  assert(!d.result.bss_matches && !d.result.selected);
  n = beacon(b, rsn, 20);
  b[n++] = 0;
  b[n++] = 0;
  wifi_observe_scan(&d, b, n);
  assert(!d.result.selected); /* Duplicate SSID. */
  n = beacon(b, rsn, 20);
  for (size_t i = 0; i < n; ++i) {
    wifi_prepare(&d, &c);
    wifi_observe_scan(&d, b, i);
    assert(!d.result.selected);
  }
  ready(&d);
  uint8_t p[18] = {1, 16};
  memcpy(p + 2, mac, 6);
  p[8] = 2;
  wifi_observe_scan(&d, p, sizeof(p));
  assert(!d.result.profile_known);
}

typedef struct {
  uint32_t clock;
  uint32_t cancel_after;
  unsigned commands;
  unsigned connects;
  unsigned disconnects;
  unsigned polls;
  unsigned phase;
  unsigned stall;
  unsigned credits;
  bool credit_forever;
  bool bad_transport;
  bool auth_test;
  bool wep;
  bool open;
  bool stream_error;
  unsigned wep_key_failure;
  unsigned wep_key_attempts, wep_key_credits;
  bool wep_key_credit_forever, wep_key_cancel;
  unsigned wep_slots;
  bool wep_shared;
  bool wep_associated;
  unsigned wep_size, wep_index;
  // 1: never answered; 2: rejected; 3: bad layout; 4, 5: send failures;
  // 6: first two replies lost; 7: first reply late, after its deadline.
  unsigned stats_mode, stats_requests;
  bool stats_reply;
  uint32_t stats_reply_at;
  bool missing_m3;
  bool bad_mic;
  bool tx_error;
  unsigned data_tx;
  unsigned data_credits;
  unsigned streams;
  bool full;
  bool duplicate;
  bool duplicated;
  bool no_dhcp;
  bool lose_link;
  bool key_error;
  bool full_disconnect;
  bool ftp_test;
  bool ftp_long;
  unsigned ftp_polls;
  bool padded_arp;
  bool padding_sent;
  bool ack_sent;
  bool bad_padding;
  unsigned unsupported_mode;
  unsigned unsupported_sent;
  bool unsupported_stream;
  bool reject_bad_m2;
  unsigned reject_mode;
  unsigned keys;
  unsigned sync_commands;
  unsigned sync_data;
  unsigned m4;
  unsigned ip_tx;
  unsigned reply_type;
  unsigned group_mode;
  unsigned group_sent;
  unsigned group_replies;
  bool group_test;
  bool group_ip_sent;
  uint32_t group_start;
  uint32_t group_arp_before;
  char order[512];
  unsigned order_bytes;
  uint8_t xid[4], packet[1600];
} Fake;

static void order(Fake *f, char c) {
  assert(f->order_bytes < sizeof(f->order) - 1);
  f->order[f->order_bytes++] = c;
}

static uint32_t ticks(void *ctx) {
  return ((Fake *)ctx)->clock;
}

static bool cancel(void *ctx) {
  Fake *f = ctx;
  return (f->cancel_after && f->polls >= f->cancel_after) ||
         (f->wep_key_cancel && f->wep_key_attempts >= 2) ||
         (f->ftp_test && f->ftp_polls >= (f->ftp_long ? 10000u : 3u)) ||
         (f->group_test && f->group_mode == 5 && f->group_sent) ||
         (f->group_test && f->group_mode == 11 && f->group_replies);
}

static RadioError command(void *ctx, uint16_t id, const uint8_t *p, size_t n) {
  Fake *f = ctx;
  if (f->group_sent) {
    if (f->group_mode == 1 && id == 4 && f->group_sent < 2) {
      return RADIO_HTC_CREDITS;
    }
    if (f->group_mode == 2 && id == 0x16) {
      return RADIO_IO;
    }
    if (f->group_mode == 3 && id == 4 && f->keys == 3) {
      return RADIO_IO;
    }
    if (f->group_mode == 7 && id == 0x16) {
      return RADIO_HTC_CREDITS;
    }
    if (f->group_mode == 8 && id == 4) {
      f->clock += 6000;
    }
    if (f->group_mode == 9 && id == 4 && !f->group_ip_sent) {
      return RADIO_HTC_CREDITS;
    }
  }
  if (f->credit_forever || f->credits) {
    if (f->credits) {
      --f->credits;
    }
    return RADIO_HTC_CREDITS;
  }
  if (f->bad_transport) {
    return RADIO_IO;
  }
  ++f->commands;
  if (id == 0x10) {
    assert((f->open || f->keys) && !n && !p);
    ++f->stats_requests;
    if (f->stats_mode == 4) {
      return RADIO_HTC_CREDITS;
    }
    if (f->stats_mode == 5) {
      return RADIO_IO;
    }
    f->stats_reply = f->stats_mode != 1 &&
                     !(f->stats_mode == 6 && f->stats_requests <= 2) &&
                     !(f->stats_mode == 7 && f->stats_requests == 1);
    if (f->stats_mode == 7 && f->stats_requests == 1) {
      f->stats_reply_at = f->clock + 1500;
    }
  } else if (id == 1 && f->open) {
    assert(n == 52 && p[0] == 1 && p[1] == 1 && p[2] == 1 && p[3] == 1 &&
           p[5] == 1 && !p[4] && !p[6]);
    assert(!f->keys && !f->sync_commands && !f->sync_data && f->streams == 1);
    assert(p[7] == 3 && !memcmp(p + 8, "AP!", 3) && !memcmp(p + 42, ap, 6) &&
           p[48] == 8);
    ++f->connects;
    f->phase = 1;
  } else if (id == 1 && f->wep) {
    if (f->wep_shared) {
      assert(f->keys == 1 && f->wep_slots == (1u << f->wep_index) &&
             !f->sync_commands && !f->sync_data);
    } else {
      assert(!f->keys && !f->wep_slots && !f->sync_commands && !f->sync_data);
    }
    assert(n == 52 && p[0] == 1 && p[1] == (f->wep_shared ? 2 : 1) &&
           p[2] == 1);
    assert(p[3] == 2 && p[5] == 2 && p[4] == f->wep_size &&
           p[6] == f->wep_size);
    ++f->connects;
    f->phase = 1;
  } else if (id == 0x16 && f->wep) {
    assert(f->streams == 1 && !f->keys && !f->sync_data && !f->sync_commands);
    assert(f->wep_shared ? (!f->connects && !f->wep_associated)
                         : (f->connects == 1 && f->wep_associated));
    assert(n == 51 && p[0] == f->wep_index && !f->wep_slots && p[1] == 2 &&
           p[3] == f->wep_size);
    assert(p[2] == 3 && p[44] == 3);
    assert(!memcmp(p + 12, vector_pmk, f->wep_size));
    ++f->wep_key_attempts;
    if (f->wep_key_credit_forever || f->wep_key_credits) {
      if (f->wep_key_credits) {
        --f->wep_key_credits;
      }
      return RADIO_HTC_CREDITS;
    }
    if (f->wep_key_failure == f->keys + 1) {
      return RADIO_IO;
    }
    f->wep_slots |= 1u << p[0];
    ++f->keys;
  } else if (id == 0x3f && (f->wep || f->open)) {
    assert(n == 5 && p[0] == 3 && !p[1] && !p[2] && !p[3] && !p[4]);
  } else if (id == 1) {
    assert(n == 52 && p[0] == 1 && p[1] == 1 && p[2] == 1 && p[3] == 4 &&
           p[5] == 4 && !p[4] && !p[6] && p[7] == 3 &&
           !memcmp(p + 8, "AP!", 3) && !memcmp(p + 42, ap, 6) && p[48] == 8 &&
           !p[49] && !p[50] && !p[51]);
    ++f->connects;
    f->phase = 1;
  } else if (id == 3) {
    assert(!n);
    ++f->disconnects;
  } else if (id == 4) {
    assert(f->full && f->m4 && !f->wep && n == 1 && p[0] == 1);
    ++f->sync_commands;
    order(f, 's');
  } else if (id == 0x16) {
    assert(f->full && f->m4 && n == 51 && f->keys < 3 &&
           f->sync_data == 1 + 2 * f->keys);
    if (f->keys == 2) {
      assert(f->group_test && f->group_sent && p[0] == 2 && p[1] == 4 &&
             p[2] == 1 && p[3] == 16 && p[44] == 3);
      assert(!memcmp(p + 4, group_rsc, 8) && !memcmp(p + 12, group_gtk, 16) &&
             cleared(p + 45, 6));
      order(f, 'R');
      ++f->keys;
      return RADIO_OK;
    }
    bool group = f->keys == 1;
    assert(p[0] == (group ? 1 : 0) && p[1] == 4 && p[2] == group &&
           p[3] == 16 && p[44] == 3);
    assert(!memcmp(p + 12, group ? key_gtk : vector_ptk + 32, 16));
    if (group) {
      assert(!memcmp(p + 4, key_rsc, 8) && cleared(p + 45, 6));
    } else {
      assert(cleared(p + 4, 8) && !memcmp(p + 45, ap, 6));
    }
    if (f->key_error) {
      return RADIO_IO;
    }
    order(f, group ? 'G' : 'K');
    ++f->keys;
  } else if (id == 5) {
    // NWM and Calico transmit 63 bytes, excluding the C struct's tail padding.
    // Enforce this boundary for WPA, WEP and Open session paths.
    uint8_t stream[63] = {0};
    stream[8] = 0x88;
    stream[9] = 0x13;
    stream[61] = 0xff;
    assert(f->auth_test && n == sizeof(stream) &&
           !memcmp(p, stream, sizeof(stream)));
    assert(!f->streams);
    if (f->wep || f->open) {
      assert(!f->keys && !f->connects && !f->sync_data && !f->ip_tx);
    }
    if (f->stream_error) {
      return RADIO_IO;
    }
    ++f->streams;
  } else {
    assert(id == 0x12 || id == 0x3f || id == 0x0a || id == 8 || id == 0x11 ||
           id == 9 || id == 0x3d);
  }
  // Only the documented key/sync commands are added in the full probe.
  return RADIO_OK;
}

static RadioError receive(
    void *ctx, uint32_t timeout, uint8_t *ep, const uint8_t **p, size_t *n) {
  Fake *f = ctx;
  f->clock += timeout;
  ++f->polls;
  *p = f->packet;
  *ep = 1;
  *n = 0;
  if (f->stats_reply_at && (int32_t)(f->clock - f->stats_reply_at) >= 0) {
    f->stats_reply_at = 0;
    f->stats_reply = true;
  }
  if (f->stats_reply) {
    f->stats_reply = false;
    memset(f->packet, 0, 218);
    le16(f->packet, 0x100b);
    f->packet[2 + 0x0c] = 5;
    f->packet[2 + 0x94] = 7;
    le16(f->packet + 2 + 0xcc, (uint16_t)-62);
    *n = f->stats_mode == 3 ? 214 : 218;
    if (f->stats_mode == 2) {
      le16(f->packet, 0x1005);
      le16(f->packet + 2, 0x10);
      f->packet[4] = 1;
      *n = 5;
    }
    return RADIO_OK;
  }
  if (f->ftp_test && ftp_server_result()->running) {
    assert(timeout == 1);
    ++f->ftp_polls;
    if (f->ftp_long) {
      f->clock += 60000u * 10;
    }
    return RADIO_HTC_TIMEOUT;
  }
  if (f->phase == 1 && f->stall != 1) {
    *n = association(f->packet);
    f->phase = (f->wep || f->open) ? 4 : 2;
    f->wep_associated = f->wep && f->stall != 3;
    if (f->stall == 3) { /* Explicit target disconnect, distinguish timeout. */
      memset(f->packet, 0, 9);
      le16(f->packet, 0x1003);
      f->packet[8] = 5;
      *n = 9;
    }
    return RADIO_OK;
  }
  if (f->open && f->phase == 4) {
    // An unsolicited WPA handshake cannot activate a supplicant or install
    // keys on an explicitly open connection.
    *n = message1(f->packet);
    *ep = 2;
    f->phase = 5;
    return RADIO_OK;
  }
  if (f->phase == 2 && !f->stall) {
    *n = message1(f->packet);
    *ep = 2;
    f->phase = 3;
    return RADIO_OK;
  }
  if (f->reject_bad_m2 && f->phase == 3 && f->data_tx) {
    if (f->reject_mode >= 10) {
      if (f->reject_mode == 10 && f->data_tx < 4) {
        *n = message1(f->packet);
        *ep = 2;
        return RADIO_OK;
      }
      // Synthetic full event, including the one-byte placeholder.
      // Modes11/12 have a truncated/excess tail and must stay fatal.
      memset(f->packet, 0, 20);
      le16(f->packet, 0x1003);
      le16(f->packet + 2, 15);
      memcpy(f->packet + 4, ap, 6);
      f->packet[10] = 5;
      *n = 13;
      if (f->reject_mode == 11) {
        f->packet[11] = 2;
      }
      if (f->reject_mode == 12) {
        *n = 14;
      }
      if (f->reject_mode == 13) {
        *n = 12;
      }
      if (f->reject_mode == 14) {
        f->packet[11] = 6;
        *n = 19;
      }
      f->phase = 4;
      return RADIO_OK;
    }
    if (f->reject_mode == 1) {
      memset(f->packet, 0, 9);
      le16(f->packet, 0x1003);
      f->packet[8] = 5;
      *n = 9;
      f->phase = 4;
      return RADIO_OK;
    }
    if (f->reject_mode == 2 || f->reject_mode == 3) {
      *n = message1(f->packet);
      *ep = 2;
      if (f->reject_mode == 3) {
        f->packet[24 + 17] ^= 1;
      }
      return RADIO_OK;
    }
  }
  if (f->auth_test && f->phase == 3 && f->data_tx && !f->missing_m3) {
    size_t bytes = f->full ? sizeof(key_full_m3) : sizeof(vector_m3);
    (void)message1(f->packet);
    memcpy(f->packet + 24, f->full ? key_full_m3 : vector_m3, bytes);
    be16(f->packet + 14, (uint16_t)(8 + bytes));
    *n = 24 + bytes;
    *ep = 5;
    f->phase = 4;
    if (f->bad_mic) {
      f->packet[24 + 81] ^= 1;
    }
    return RADIO_OK;
  }
  if (f->full && f->keys == 2 && f->duplicate && !f->duplicated) {
    (void)message1(f->packet);
    memcpy(f->packet + 24, key_full_m3, sizeof(key_full_m3));
    be16(f->packet + 14, 8 + sizeof(key_full_m3));
    *n = 24 + sizeof(key_full_m3);
    *ep = 5;
    f->duplicated = true;
    return RADIO_OK;
  }
  if (f->reply_type && !f->no_dhcp) {
    uint8_t eth[600];
    size_t bytes = ipt_reply(eth, mac, f->xid, f->reply_type);
    if (f->ftp_long) {
      memset(eth + 42 + 240 + 11, 255, 4); /* Infinite synthetic DHCP lease. */
    }
    *n = sizeof(f->packet);
    assert(net_eth_to_nwm(eth, bytes, f->packet, n));
    if (f->reply_type == 5) {
      f->ack_sent = true;
    }
    *ep = 2;
    f->reply_type = 0;
    return RADIO_OK;
  }
  if (f->padded_arp && f->ack_sent && !f->padding_sent) {
    uint8_t arp[60];
    size_t bytes = ipt_arp(arp, mac, false);
    arp[41] = 99; /* Other host; no offered-IP conflict. */
    memset(f->packet, 0, sizeof(f->packet));
    *n = sizeof(f->packet);
    assert(net_eth_to_nwm(arp, bytes, f->packet, n) && *n == 52);
    *n = 62;
    *ep = 2;
    f->padding_sent = true;
    if (f->bad_padding) {
      f->packet[61] = 1;
    }
    return RADIO_OK;
  }
  if (f->unsupported_mode && (f->ack_sent || f->no_dhcp) &&
      net_ip_result()->started && !net_ip_result()->stopped &&
      (!f->unsupported_sent || f->unsupported_stream)) {
    // Synthetic unrelated LLC with the observed extent, not a capture.
    memset(f->packet, 0, sizeof(f->packet));
    *n = 62;
    *ep = 2;
    be16(f->packet + 14, 46);
    f->packet[16] = f->packet[17] = 0x42;
    f->packet[18] = 3;
    if (f->unsupported_mode == 2) {
      memcpy(f->packet + 16,
             (uint8_t[]){0xaa, 0xaa, 3, 0x12, 0x34, 0x56, 0x88, 0x8e},
             8);
    }
    if (f->unsupported_mode == 3) {
      be16(f->packet + 14, 47); /* Truncated envelope stays fatal. */
    }
    if (f->unsupported_mode == 4) {
      be16(f->packet + 14, 36);
      f->packet[61] = 1;
    }
    ++f->unsupported_sent;
    return RADIO_OK;
  }
  if (f->lose_link && net_ip_result()->ready) {
    memset(f->packet, 0, 9);
    le16(f->packet, 0x1003);
    f->packet[8] = 5;
    *n = 9;
    if (f->full_disconnect) {
      memset(f->packet, 0, 13);
      le16(f->packet, 0x1003);
      le16(f->packet + 2, 15);
      memcpy(f->packet + 4, ap, 6);
      f->packet[10] = 5;
      *n = 13;
    }
    return RADIO_OK;
  }
  if (f->group_test && net_ip_result()->ready) {
    if (!f->group_sent || (f->group_mode == 1 && f->group_sent == 1) ||
        (f->group_mode == 10 && f->group_replies == 1 && f->group_sent == 1)) {
      const uint8_t *g = f->group_sent ? group_retry : group_first;
      (void)message1(f->packet);
      memcpy(f->packet + 24, g, sizeof(group_first));
      be16(f->packet + 14, 8 + sizeof(group_first));
      *n = 24 + sizeof(group_first);
      *ep = 2;
      if (!f->group_sent) {
        f->group_start = f->clock;
        f->group_arp_before = net_ip_result()->arp_received;
      }
      ++f->group_sent;
      if (f->group_mode == 6) {
        f->packet[24 + 81] ^= 1;
      }
      return RADIO_OK;
    }
    if (f->group_mode == 9 && !f->group_ip_sent) {
      uint8_t arp[60];
      size_t bytes = ipt_arp(arp, mac, false);
      arp[41] = 99;
      *n = sizeof(f->packet);
      assert(net_eth_to_nwm(arp, bytes, f->packet, n));
      *ep = 2;
      f->group_ip_sent = true;
      return RADIO_OK;
    }
  }
  return RADIO_HTC_TIMEOUT;
}

static RadioError transmit(void *ctx, uint8_t ep, const uint8_t *p, size_t n) {
  Fake *f = ctx;
  assert(f->auth_test && f->streams == 1 && ep == 2);
  if (f->full && n == 2) {
    assert(!p[0] && p[1] == 2 && f->sync_commands == f->sync_data + 1);
    ++f->sync_data;
    order(f, 'S');
    return RADIO_OK;
  }
  if (f->full && n >= 24 && p[22] == 8) {
    assert(f->open  ? (!f->keys && !f->sync_data && !f->m4)
           : f->wep ? (f->keys == 1 && !f->sync_data && !f->m4)
                    : (f->keys >= 2 && f->sync_data >= 4 && f->m4));
    uint8_t eth[NET_ETH_MAX];
    size_t bytes = sizeof(eth);
    assert(net_nwm_to_eth(p, n, eth, &bytes));
    ++f->ip_tx;
    unsigned type = ipt_dhcp_type(eth, bytes);
    if (type == 1 || type == 3) {
      memcpy(f->xid, eth + 46, 4);
      f->reply_type = type == 1 ? 2 : 5;
    }
    return RADIO_OK;
  }
  assert(n == 145 || (f->full && n == 123));
  assert(!p[0] && !p[1] && !memcmp(p + 2, ap, 6) && !memcmp(p + 8, mac, 6));
  assert(!p[14] && p[15] == n - 16 &&
         !memcmp(p + 16, (uint8_t[]){170, 170, 3, 0, 0, 0, 136, 142}, 8));
  if (f->group_sent && n == 123 && p[30] == 2) {
    assert(f->keys == 3 && f->sync_data == 6 && f->sync_commands == 6);
    assert(!memcmp(
        p + 24, f->group_replies == 0 ? group_reply : group_retry_reply, 99));
    if (f->group_mode == 4) {
      return RADIO_HTC_CREDITS;
    }
    ++f->group_replies;
    ++f->data_tx;
    order(f, 'g');
    return RADIO_OK;
  }
  if (f->reject_bad_m2) {
    assert(n == 145 && !memcmp(p + 24, vector_m2, 81) &&
           !memcmp(p + 24 + 97, vector_m2 + 97, 24));
    // Correct-AP KCK from the independent PTK vector rejects the actual
    // produced M2 MIC; this is not a success-returning fake auth branch.
    uint8_t copy[121], mic[20];
    memcpy(copy, p + 24, 121);
    memset(copy + 81, 0, 16);
    assert(wifi_hmac_sha1(vector_ptk, 16, copy, 121, mic));
    assert(!memcmp(mic, vector_m2 + 81, 16) && memcmp(mic, p + 24 + 81, 16));
    f->missing_m3 = f->reject_mode != 4;
  } else {
    assert(!memcmp(p + 24, n == 145 ? vector_m2 : key_m4, n - 24));
  }
  if (f->data_credits) {
    --f->data_credits;
    return RADIO_HTC_CREDITS;
  }
  if (f->tx_error) {
    return RADIO_IO;
  }
  if (n == 123) {
    ++f->m4;
    order(f, '4');
  } else {
    order(f, '2');
  }
  ++f->data_tx;
  return RADIO_OK;
}

static WifiLink link(Fake *f) {
  return (WifiLink){f, command, receive, ticks, cancel, 1, 1, 0x3c, NULL, 0};
}

static void state_tests(void) {
  WifiConfig c = config();
  WifiSession d;
  Fake f = {0};
  WifiLink l = link(&f);
  selected(&d, &c);
  f.clock = UINT32_MAX - 100;
  f.credits = 3;
  assert(wifi_session_run(&d, &l, NULL) == WIFI_OK);
  assert(f.connects == 1 && f.disconnects == 1 && f.commands == 9 &&
         d.result.associated && d.result.eapol_m1);
  assert(d.result.disconnect_submitted && d.result.elapsed_ticks == 100 &&
         !d.link);
  assert(cleared(d.mac, 6) && cleared(d.bssid, 6));
  const WifiSessionError expected[] = {
      WIFI_ASSOC_TIMEOUT, WIFI_EAPOL_TIMEOUT, WIFI_DISCONNECTED};
  for (unsigned i = 1; i <= 3; ++i) {
    memset(&f, 0, sizeof(f));
    f.stall = i;
    selected(&d, &c);
    assert(wifi_session_run(&d, &l, NULL) == expected[i - 1]);
    assert(f.connects == 1 && !f.disconnects && !d.result.eapol_m1 &&
           f.clock <= 10020);
  }
  memset(&f, 0, sizeof(f));
  f.credit_forever = true;
  selected(&d, &c);
  assert(wifi_session_run(&d, &l, NULL) == WIFI_CREDIT_TIMEOUT &&
         f.clock == 1000 && !f.commands);
  memset(&f, 0, sizeof(f));
  f.cancel_after = 2;
  f.stall = 1;
  selected(&d, &c);
  assert(wifi_session_run(&d, &l, NULL) == WIFI_CANCELLED && !f.disconnects);
  memset(&f, 0, sizeof(f));
  f.bad_transport = true;
  selected(&d, &c);
  assert(wifi_session_run(&d, &l, NULL) == WIFI_TRANSPORT &&
         d.result.transport_error == RADIO_IO);
  memset(&f, 0, sizeof(f));
  selected(&d, &c);
  d.result.profile_known = false;
  assert(wifi_session_run(&d, &l, NULL) == WIFI_UNSUPPORTED_PROFILE &&
         !f.commands);
  selected(&d, &c);
  d.result.selected = false;
  assert(wifi_session_run(&d, &l, NULL) == WIFI_NO_WPA2_AES_AP && !f.commands);
  selected(&d, &c);
  d.result.selected = false;
  d.result.malformed_rsn = 1;
  assert(wifi_session_run(&d, &l, NULL) == WIFI_BAD_RSN && !f.commands);
  wifi_prepare(&d, &c);
  assert(wifi_session_run(&d, &l, NULL) == WIFI_MAC_MISSING && !f.commands);
  l.ticks_per_ms = UINT32_MAX;
  assert(wifi_session_run(&d, &l, NULL) == WIFI_ARGUMENT);
}

static void disconnect_tests(void) {
  WifiConfig c = config();
  WifiSession d;
  selected(&d, &c);
  // All u8 tail lengths, exact-sized allocations for ASan, both accepted
  // extents and adjacent under/over-length failures. Contents are synthetic
  // and never interpreted as IEs or copied into public result metadata.
  for (unsigned declared = 0; declared <= 255; ++declared) {
    for (int spare = -1; spare <= 2; ++spare) {
      if (!declared && spare < 0) {
        continue;
      }
      size_t available = (size_t)((int)declared + spare), n = 12 + available;
      uint8_t *b = malloc(n);
      assert(b);
      memset(b, 0xa5, n);
      le16(b, 0x1003);
      le16(b + 2, 0x010f);
      memcpy(b + 4, ap, 6);
      b[10] = 5;
      b[11] = (uint8_t)declared;
      bool valid = spare == 0 || spare == 1;
      assert(wifi_decode_event(&d, b, n) ==
             (valid ? WIFI_DISCONNECTED : WIFI_EVENT_FORMAT));
      assert(d.result.disconnect_valid == valid && d.result.disconnect_full);
      assert(d.result.disconnect_bytes == n - 2 &&
             d.result.disconnect_tail_bytes == available &&
             d.result.disconnect_assoc_bytes == declared);
      assert(d.result.disconnect_status == (valid ? 0x010f : 0) &&
             d.result.disconnect_reason == (valid ? 5 : 0));
      free(b);
    }
  }
  // Exact compact7/9 forms from the donor, with rejected neighbouring
  // lengths, clear all previous full-event diagnostics.
  for (size_t body = 0; body < 10; ++body) {
    uint8_t *b = malloc(body + 2);
    assert(b);
    memset(b, 0, body + 2);
    le16(b, 0x1003);
    if (body >= 6) {
      memcpy(b + 2, ap, 6);
    }
    if (body >= 7) {
      b[8] = 5;
    }
    bool valid = body == 7 || body == 9;
    assert(wifi_decode_event(&d, b, body + 2) ==
           (valid ? WIFI_DISCONNECTED : WIFI_EVENT_FORMAT));
    assert(d.result.disconnect_valid == valid && !d.result.disconnect_full);
    assert(!d.result.disconnect_status &&
           d.result.disconnect_reason == (valid ? 5 : 0));
    assert(d.result.disconnect_bytes == body &&
           !d.result.disconnect_assoc_bytes && !d.result.disconnect_tail_bytes);
    free(b);
  }
}

static void frame_tests(void) {
  WifiConfig c = config();
  WifiSession d;
  Fake f = {0};
  WifiLink l = link(&f);
  uint8_t b[256];
  // M3-008 logged an 11-byte disconnect body, not its private bytes or
  // declared tail length. This source-based candidate is synthetic:
  // packed WMI_DISCONNECT_EVENT has 10 fixed bytes + assocInfo[1].
  selected(&d, &c);
  memset(b, 0, 13);
  le16(b, 0x1003);
  le16(b + 2, 15);
  memcpy(b + 4, ap, 6);
  b[10] = 5;
  b[12] = 0xa5;
  assert(wifi_decode_event(&d, b, 13) == WIFI_DISCONNECTED &&
         d.result.disconnect_valid);
  for (size_t n = 0; n < 31; ++n) {
    selected(&d, &c);
    d.result.stage = WIFI_ASSOC_WAIT;
    association(b);
    assert(wifi_decode_event(&d, b, n) != WIFI_OK && !d.result.associated);
  }
  selected(&d, &c);
  d.result.stage = WIFI_ASSOC_WAIT;
  size_t n = association(b);
  b[4] ^= 2;
  assert(wifi_decode_event(&d, b, n) == WIFI_ASSOC_MISMATCH);
  b[4] ^= 2;
  assert(wifi_decode_event(&d, b, n) == WIFI_OK && d.result.associated);
  assert(wifi_decode_event(&d, b, n) ==
         WIFI_EVENT_FORMAT); /* Duplicate connect. */
  const uint8_t err[] = {5, 16, 1, 0, 2};
  assert(wifi_decode_event(&d, err, 5) == WIFI_WMI_ERROR &&
         d.result.command_error_valid);
  assert(wifi_decode_event(&d, err, 2) == WIFI_WMI_ERROR &&
         !d.result.command_error_valid);
  d.link = &l;
  d.result.stage = WIFI_EAPOL_WAIT;
  n = message1(b);
  b[0] = (uint8_t)-61;
  d.clock_ms = 123;
  assert(wifi_decode_data(&d, 2, b, n) == WIFI_OK && d.result.eapol_m1);
  assert(d.result.signal_valid && d.result.signal_dbm == -61 &&
         d.result.signal_ms == 123);
  d.result.signal_valid = false;
  b[0] = (uint8_t)-42;
  assert(wifi_decode_data(&d, 2, b, 1) == WIFI_DATA_FORMAT);
  assert(!d.result.signal_valid);
  b[0] = 0;
  assert(!wifi_decode_data(&d, 2, b, n) && !d.result.signal_valid);
  for (size_t i = 0; i < n; ++i) {
    d.result.eapol_m1 = false;
    assert(wifi_decode_data(&d, 2, b, i) != WIFI_OK && !d.result.eapol_m1);
  }
  const unsigned mutate[] = {0, 1, 2, 4, 5, 6, 7, 8, 17, 81, 97, 98};
  for (size_t i = 0; i < sizeof(mutate) / sizeof(*mutate); ++i) {
    message1(b);
    if (mutate[i] == 17) {
      b[24 + 17] = 0;
    } else {
      b[24 + mutate[i]] ^= 0x40;
    }
    d.result.eapol_m1 = false;
    assert(wifi_decode_data(&d, 2, b, n) == WIFI_EAPOL_FORMAT &&
           !d.result.eapol_m1);
  }
  message1(b);
  b[2] ^= 2;
  assert(wifi_decode_data(&d, 2, b, n) == WIFI_EAPOL_FORMAT);
  message1(b);
  assert(wifi_decode_data(&d, 1, b, n) == WIFI_DATA_FORMAT);
  b[1] = 0x80;
  assert(wifi_decode_data(&d, 2, b, n) == WIFI_DATA_FORMAT);
  message1(b);
  b[23] = 0;
  assert(wifi_decode_data(&d, 2, b, n) == WIFI_OK &&
         d.result.ignored_data == 1);
  message1(b);
  b[123] = 0xdd;
  b[124] = 1;
  b[125] = 0;
  be16(b + 14, 110);
  be16(b + 26, 98);
  be16(b + 121, 3);
  assert(wifi_decode_data(&d, 2, b, 126) == WIFI_OK);
  b[124] = 2;
  assert(wifi_decode_data(&d, 2, b, 126) == WIFI_EAPOL_FORMAT);
}

static void auth_tests(void) {
  WifiConfig c = config();
  WifiSession d;
  Fake f = {0};
  WifiLink l = link(&f);
  WifiAuth a;
  l.transmit = transmit;
  l.tx_endpoint = 2;
  for (unsigned mode = 0; mode < 7; ++mode) {
    f = (Fake){.auth_test = true, .full = true, .clock = UINT32_MAX - 100};
    selected(&d, &c);
    assert(init_auth(&a, vector_pmk));
    d.auth = &a;
    if (mode == 1) {
      f.missing_m3 = true;
    }
    if (mode == 2) {
      f.bad_mic = true;
    }
    if (mode == 3) {
      f.data_credits = 60;
    }
    if (mode == 4) {
      f.tx_error = true;
    }
    if (mode == 5) {
      f.data_credits = 4;
      f.cancel_after = 3;
    }
    if (mode == 6) {
      f.data_credits = 3;
    }
    const WifiSessionError want[] = {WIFI_OK,
                                     WIFI_AUTH_TIMEOUT,
                                     WIFI_AUTH_TIMEOUT,
                                     WIFI_CREDIT_TIMEOUT,
                                     WIFI_TRANSPORT,
                                     WIFI_CANCELLED,
                                     WIFI_OK};
    assert(wifi_session_run(&d, &l, NULL) == want[mode]);
    assert(cleared(&a.secret, sizeof(a.secret)) && !a.result.initialized &&
           !d.link);
    assert(d.result.associated && d.result.eapol_m1 && f.streams == 1);
    if (!want[mode]) {
      assert(a.result.m3_verified && a.result.m2_submitted == 1 &&
             f.data_tx == 2 && f.disconnects == 1);
      assert(d.result.data_tx_frames == 2 && d.result.data_tx_bytes == 268);
    } else {
      assert(!f.disconnects && !a.result.m3_verified);
    }
    if (mode == 2) {
      assert(!a.result.key_mask);
    }
  }
  selected(&d, &c);
  assert(init_auth(&a, vector_pmk));
  d.auth = &a;
  l.tx_endpoint = 1;
  assert(wifi_session_run(&d, &l, NULL) == WIFI_ARGUMENT &&
         cleared(&a.secret, sizeof(a.secret)));
}

static void config_tests(void) {
  const char valid[] =
      "schema=m3-preflight-v1\nexport_root=sd:/ftp/"
      "\nfirmware_profile=ar6014-nwm-11264\nscan_ssid_hex=415021\n";
  WifiConfig c;
  assert(!wifi_parse_config(valid, sizeof(valid) - 1, &c) &&
         c.ssid_length == 3);
  assert(wifi_parse_scan_config(valid, sizeof(valid) - 1, &c) &&
         cleared(&c, sizeof(c)));
  const char missing[] =
      "schema=m3-preflight-v1\nexport_root=sd:/ftp/"
      "\nfirmware_profile=ar6014-nwm-11264\n";
  assert(wifi_parse_config(missing, sizeof(missing) - 1, &c) ==
             LEGACY_CONFIG_MISSING &&
         cleared(&c, sizeof(c)));
  assert(wifi_parse_config(valid, sizeof(valid) - 1, NULL));
}

static void dhcp_tests(void) {
  WifiConfig c = config();
  WifiSession d;
  Fake f;
  WifiAuth a;
  WifiLink l = link(&f);
  l.transmit = transmit;
  l.tx_endpoint = 2;
  const WifiSessionError want[] = {WIFI_OK,
                                   WIFI_OK,
                                   WIFI_DHCP_TIMEOUT,
                                   WIFI_DISCONNECTED,
                                   WIFI_AUTH_TIMEOUT,
                                   WIFI_TRANSPORT,
                                   WIFI_OK,
                                   WIFI_DATA_FORMAT,
                                   WIFI_OK,
                                   WIFI_OK,
                                   WIFI_DATA_FORMAT,
                                   WIFI_DATA_FORMAT,
                                   WIFI_OK,
                                   WIFI_DHCP_TIMEOUT,
                                   WIFI_DISCONNECTED};
  for (unsigned mode = 0; mode < sizeof(want) / sizeof(*want); ++mode) {
    f = (Fake){.auth_test = true, .full = true};
    selected(&d, &c);
    assert(init_auth(&a, vector_pmk));
    d.auth = &a;
    d.ip_enabled = true;
    d.ip_seed = 42;
    f.duplicate = mode == 1;
    f.no_dhcp = mode == 2;
    f.lose_link = mode == 3 || mode == 14;
    f.full_disconnect = mode == 14;
    f.bad_mic = mode == 4;
    f.key_error = mode == 5;
    f.padded_arp = mode == 6 || mode == 7;
    f.bad_padding = mode == 7;
    if (mode >= 8 && mode <= 13) {
      f.unsupported_mode = mode < 12 ? mode - 7 : 1;
    }
    f.unsupported_stream = mode == 12 || mode == 13;
    if (mode == 13) {
      f.no_dhcp = true;
    }
    WifiSessionError e = wifi_session_run(&d, &l, NULL);
    if (e != want[mode]) {
      fprintf(stderr,
              "full probe mode %u got %s auth %s DHCP %u\n",
              mode,
              wifi_error_name(e),
              wifi_auth_error_name(a.result.error),
              net_ip_result()->dhcp_state);
    }
    assert(e == want[mode] && cleared(&a.secret, sizeof(a.secret)));
    assert(!net_ip_result()->ready && !net_ip_result()->tx_depth &&
           !net_ip_result()->udp_used && !net_ip_result()->pbuf_used &&
           !net_ip_result()->mem_used);
    if (mode < 4 || mode >= 6) {
      assert(f.keys == 2 && f.sync_commands == 4 && f.sync_data == 4 &&
             f.m4 == 1);
      assert(!strncmp(f.order, "24sSKsSsSGsS", 11) &&
             d.result.keys_submitted == 2 && a.result.key_mask == 3);
      assert(net_ip_result()->stopped && net_ip_result()->address_cleared);
      if (mode == 0 || mode == 1 || mode == 3 || mode == 6 || mode == 8 ||
          mode == 9 || mode == 12 || mode == 14) {
        assert(net_ip_result()->lease_obtained);
      } else {
        assert(!net_ip_result()->lease_obtained);
      }
    } else {
      assert(!f.keys && !d.result.keys_submitted);
    }
    assert(f.disconnects == (!want[mode] ? 1u : 0u));
    if (mode == 6) {
      assert(f.padding_sent && d.result.padded_frames == 1 &&
             d.result.padding_bytes == 10 && d.result.padded_arp_frames == 1 &&
             !d.result.padded_ip_frames);
    }
    if (mode == 7) {
      assert(f.padding_sent && !d.result.padded_frames &&
             d.result.frame.check == NET_FRAME_PADDING);
      assert(d.result.frame.declared == 36 && d.result.frame.available == 46 &&
             !d.result.frame.snap_valid);
      assert(net_ip_result()->dhcp_state_before_stop == 8 &&
             !net_ip_result()->lease_obtained);
    }
    if (mode == 8 || mode == 9 || mode == 12 || mode == 13) {
      assert(f.unsupported_sent && d.result.ignored_data == f.unsupported_sent);
      assert(d.result.unsupported_llc == (mode == 9 ? 0 : f.unsupported_sent));
      assert(d.result.unsupported_oui == (mode == 9 ? f.unsupported_sent : 0));
      assert(d.result.ignored_frame.check == NET_FRAME_SNAP &&
             d.result.ignored_frame.declared == 46);
      assert(d.result.ignored_frame.llc_snap == (mode == 9) &&
             !d.result.ignored_frame.snap_valid &&
             !d.result.ignored_frame.ethertype);
      assert(d.result.eapol_frames == 2 && a.result.m3_verified &&
             a.result.m4_submitted == 1);
      assert(net_ip_result()->rx_frames ==
             (mode == 13 ? 0u : 2u)); /* Unsupported bytes never reach IP. */
      if (mode >= 12) {
        assert(f.unsupported_sent >
               100); /* Flood does not starve timers/deadlines. */
      }
    }
    if (mode == 10 || mode == 11) {
      assert(d.result.frame.check ==
             (mode == 10 ? NET_FRAME_TRUNCATED : NET_FRAME_PADDING));
      assert(!d.result.unsupported_llc && !d.result.unsupported_oui &&
             !d.result.ignored_data);
    }
    if (mode == 14) {
      assert(d.result.disconnect_full && d.result.disconnect_valid &&
             d.result.disconnect_status == 15 &&
             d.result.disconnect_reason == 5 &&
             !d.result.disconnect_assoc_bytes &&
             d.result.disconnect_tail_bytes == 1);
    }
    assert(f.clock < 35000);
  }
}

static void wrong_key_tests(void) {
  WifiConfig c = config();
  WifiSession d;
  WifiAuth a;
  Fake f;
  WifiLink l = link(&f);
  l.transmit = transmit;
  l.tx_endpoint = 2;
  const struct {
    unsigned scenario;
    WifiSessionError expected;
  } cases[] = {
      {0, WIFI_AUTH_TIMEOUT},
      {1, WIFI_DISCONNECTED},
      {2, WIFI_AUTH_TIMEOUT},
      {3, WIFI_AUTH_TIMEOUT},
      {4, WIFI_AUTH_TIMEOUT},
      {5, WIFI_CANCELLED},
      {6, WIFI_CREDIT_TIMEOUT},
      {7, WIFI_NO_WPA2_AES_AP},
      {10, WIFI_DISCONNECTED},
      {11, WIFI_EVENT_FORMAT},
      {12, WIFI_EVENT_FORMAT},
      {13, WIFI_DISCONNECTED},
      {14, WIFI_DISCONNECTED},
  };
  for (unsigned i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
    unsigned mode = cases[i].scenario;
    f = (Fake){.auth_test = true,
               .full = true,
               .reject_bad_m2 = true,
               .reject_mode = mode,
               .clock = UINT32_MAX - 100};
    selected(&d, &c);
    d.auth = &a;
    uint8_t original[32], nonce[32];
    memcpy(original, vector_pmk, 32);
    memcpy(nonce, vector_snonce, 32);
    uint8_t wrong[32];
    memcpy(wrong, original, sizeof(wrong));
    wrong[0] ^= 1;
    assert(init_auth(&a, wrong));
    wifi_secret_clear(wrong, sizeof(wrong));
    assert(wifi_auth_random_source(&a, fixed_random, NULL));
    assert(!memcmp(original, vector_pmk, 32) &&
           !memcmp(nonce, vector_snonce, 32));
    if (mode == 5) {
      f.cancel_after = 3;
    }
    if (mode == 6) {
      f.data_credits = 60;
    }
    if (mode == 7) {
      d.result.selected = false;
    }
    WifiSessionError e = wifi_session_run(&d, &l, NULL);
    if (e != cases[i].expected) {
      fprintf(stderr,
              "wrong-key scenario %u: %s / %s\n",
              mode,
              wifi_error_name(e),
              wifi_auth_error_name(a.result.error));
    }
    assert(e == cases[i].expected);
    assert(cleared(&a.secret, sizeof(a.secret)) && !a.result.initialized &&
           !a.result.reply_pending);
    assert(!f.keys && !f.sync_commands && !f.sync_data && !f.m4 && !f.ip_tx);
    assert(!net_ip_result()->started && !tcp_diag_result()->started);
    assert(!net_ip_result()->mem_used && !net_ip_result()->pbuf_used &&
           !net_ip_result()->udp_used);
    assert((uint32_t)(f.clock - (UINT32_MAX - 100)) <= 6100);
    if (mode == 2) {
      assert(a.result.m2_submitted >= 4 && !a.result.key_mask);
    }
    if (mode == 3) {
      assert(!a.result.key_mask);
    }
    if (mode == 4) {
      assert(!a.result.key_mask);
    }
    if (mode >= 10) {
      assert(d.result.disconnect_full &&
             d.result.disconnect_valid ==
                 (cases[i].expected == WIFI_DISCONNECTED));
    }
    if (mode == 10) {
      assert(a.result.m2_submitted == 4 && !d.result.disconnect_assoc_bytes &&
             d.result.disconnect_tail_bytes == 1);
    }
  }
}

static void static_ip_tests(void) {
  WifiConfig wifi = config();
  WifiSession session;
  WifiAuth auth;
  Fake fake = {.auth_test = true, .full = true, .no_dhcp = true};
  WifiLink transport = link(&fake);
  transport.transmit = transmit;
  transport.tx_endpoint = 2;
  selected(&session, &wifi);
  assert(init_auth(&auth, vector_pmk));
  session.auth = &auth;
  session.ip_enabled = true;
  session.ip_config = (NetIpConfig){.manual = true,
                                    .address = {192, 0, 2, 42},
                                    .netmask = {255, 255, 255, 0}};
  assert(wifi_session_run(&session, &transport, NULL) == WIFI_OK);
  assert(net_ip_result()->static_address && net_ip_result()->lease_obtained &&
         !net_ip_result()->dhcp_state && !fake.reply_type &&
         !session.result.stage_ticks[WIFI_DHCP_WAIT] &&
         session.result.stage_ticks[WIFI_STATIC_IP_READY]);
  assert(net_ip_result()->stopped && net_ip_result()->address_cleared &&
         !net_ip_result()->ready && !net_ip_result()->udp_used &&
         !net_ip_result()->pbuf_used && !net_ip_result()->mem_used);
}

static void group_tests(void) {
  WifiConfig c = config();
  WifiSession d;
  Fake f;
  WifiAuth a;
  WifiLink l = link(&f);
  l.transmit = transmit;
  l.tx_endpoint = 2;
  const WifiSessionError want[] = {WIFI_OK,
                                   WIFI_OK,
                                   WIFI_TRANSPORT,
                                   WIFI_TRANSPORT,
                                   WIFI_CREDIT_TIMEOUT,
                                   WIFI_CANCELLED,
                                   WIFI_OK,
                                   WIFI_CREDIT_TIMEOUT,
                                   WIFI_GROUP_TIMEOUT,
                                   WIFI_OK,
                                   WIFI_OK,
                                   WIFI_CANCELLED};
  for (unsigned mode = 0; mode < sizeof(want) / sizeof(*want); ++mode) {
    f = (Fake){.auth_test = true,
               .full = true,
               .group_test = true,
               .group_mode = mode,
               .clock = UINT32_MAX - 100};
    selected(&d, &c);
    assert(init_auth(&a, vector_pmk));
    d.auth = &a;
    d.ip_enabled = true;
    d.ip_seed = 42;
    if (mode == 11) {
      d.tcp_probe = true;
      assert(net_tcp_seed(vector_pmk, vector_snonce));
    }
    WifiSessionError e = wifi_session_run(&d, &l, NULL);
    if (e != want[mode]) {
      fprintf(stderr,
              "group integration %u: %s / %s\n",
              mode,
              wifi_error_name(e),
              wifi_auth_error_name(a.result.error));
    }
    assert(e == want[mode] && f.group_sent && net_ip_result()->lease_obtained);
    assert(cleared(&a.secret, sizeof(a.secret)) && !d.group_servicing &&
           !a.result.reply_pending);
    assert(net_ip_result()->stopped && net_ip_result()->address_cleared &&
           !net_ip_result()->ready);
    assert(!net_ip_result()->mem_used && !net_ip_result()->pbuf_used &&
           !net_ip_result()->udp_used && !net_ip_result()->tx_depth);
    if ((!e && mode != 6) || mode == 11) {
      assert(f.keys == 3 && d.result.keys_submitted == 3 &&
             a.result.group_keys_submitted == 1);
      assert(f.sync_commands == 6 && f.sync_data == 6 &&
             f.group_replies == ((mode == 1 || mode == 10) ? 2u : 1u));
      assert(!strncmp(f.order, "24sSKsSsSGsSsSRsSg", 17));
      assert(a.result.group2_submitted == f.group_replies);
      assert(a.queued_keys == 3); /* Retries never reinstall GTK. */
      if (mode == 11) {
        assert(!f.disconnects && d.result.stage == TCP_DIAG_WAIT);
        assert(tcp_diag_result()->started && tcp_diag_result()->stopped &&
               tcp_diag_result()->secret_cleared);
        assert(!net_ip_result()->tcp_used &&
               !net_ip_result()->tcp_listen_used &&
               !net_ip_result()->tcp_seg_used);
      } else {
        assert(f.disconnects == 1 && d.result.stage == WIFI_DISCONNECT);
      }
    } else if (mode == 6) {
      assert(f.keys == 2 && !f.group_replies &&
             f.disconnects == 1); /* Bad MIC ignored; link remains usable. */
    } else {
      assert(!f.group_replies && !a.result.group2_submitted && !f.disconnects);
      assert(f.keys == ((mode == 3 || mode == 4) ? 3u : 2u));
      if (mode != 5 && mode != 6) {
        assert(d.result.stage == WIFI_GROUP_UPDATE);
      }
      assert((uint32_t)(f.clock - f.group_start) <= 6000);
    }
    if (mode == 6) {
      assert(!a.result.error && !a.result.group_keys_submitted);
    }
    if (mode == 9) {
      // lwIP protocol statistics are cumulative across fake boots.
      assert(f.group_ip_sent &&
             net_ip_result()->arp_received == f.group_arp_before + 1 &&
             net_ip_result()->rx_frames == 3);
    }
  }
}

static bool no_fs_begin(void *ctx, FtpOp op, const char *path) {
  (void)ctx;
  (void)op;
  (void)path;
  assert(!"No client has requested storage");
  return false;
}

static bool no_fs_poll(void *ctx, FtpFsResult *r) {
  (void)ctx;
  (void)r;
  assert(!"No storage job exists");
  return false;
}

static void ftp_poll_budget(void) {
  WifiConfig c = config();
  WifiSession d;
  WifiAuth a;
  Fake f = {.auth_test = true, .full = true, .ftp_test = true};
  WifiLink l = link(&f);
  l.transmit = transmit;
  l.tx_endpoint = 2;
  FtpConfig ftp = {.user = "fixture",
                   .password = "test-only",
                   .port = 2121,
                   .first = 50010,
                   .last = 50073,
                   .sessions = 1};
  FtpIo io = {.begin = no_fs_begin, .poll = no_fs_poll};
  selected(&d, &c);
  assert(init_auth(&a, vector_pmk));
  d.auth = &a;
  d.ip_enabled = true;
  d.ip_seed = 42;
  d.ftp_config = &ftp;
  d.ftp_storage = &io;
  assert(wifi_session_run(&d, &l, NULL) == WIFI_CANCELLED && f.ftp_polls == 3);
  assert(d.result.target_stats.enabled && d.result.target_stats.reports &&
         d.result.signal_valid && d.result.signal_dbm == -62);
  assert(d.result.stage == FTP_SERVING && d.result.rx_polls >= 3 &&
         d.result.rx_poll_timeouts >= 3);
  assert(ftp_server_drained() && net_ip_result()->stopped &&
         !net_ip_result()->tcp_listen_used);
  // Simulate nearly seven days, crossing the raw tick counter several times.
  // Actual lwIP/FTP/auth timers run; only operator cancellation ends service.
  f = (Fake){.auth_test = true,
             .full = true,
             .ftp_test = true,
             .ftp_long = true,
             .clock = UINT32_MAX - 100};
  l = link(&f);
  l.ticks_per_ms = 10;
  l.transmit = transmit;
  l.tx_endpoint = 2;
  selected(&d, &c);
  assert(init_auth(&a, vector_pmk));
  d.auth = &a;
  d.ip_enabled = true;
  d.ip_seed = 42;
  d.ftp_config = &ftp;
  d.ftp_storage = &io;
  assert(wifi_session_run(&d, &l, NULL) == WIFI_CANCELLED &&
         f.ftp_polls == 10000);
  assert(d.clock_ms >= 600000000u && d.clock_ms < 600020000u);
  assert(ftp_server_drained() && !net_ip_result()->tcp_listen_used);
}

static void ftp_stage_input(void) {
  WifiConfig c = config();
  WifiSession d;
  WifiAuth a = {0};
  Fake f = {0};
  WifiLink l = link(&f);
  selected(&d, &c);
  d.link = &l;
  d.auth = &a;
  d.ip_enabled = true;
  d.result.stage = FTP_SERVING;
  a.result.key_mask = 3;
  assert(net_ip_start(mac, 42, 0, NULL));
  uint8_t eth[60], wire[80];
  size_t n = sizeof(wire);
  size_t bytes = ipt_arp(eth, mac, false);
  assert(net_eth_to_nwm(eth, bytes, wire, &n));
  uint32_t before = net_ip_result()->rx_frames;
  assert(!wifi_decode_data(&d, 2, wire, n));
  assert(net_ip_result()->rx_frames == before + 1);
  // Full native NWM envelope reaches lwIP in FTP stage. No payload capture.
  uint8_t full[1524] = {0};
  full[14] = 5;
  full[15] = 228;
  memcpy(full + 16, (uint8_t[]){0xaa, 0xaa, 3, 0, 0, 0, 8, 0}, 8);
  memset(full + 2, 255, 6);
  memcpy(full + 8, ipt_server_mac, 6);
  uint8_t *ip = full + 24;
  ip[0] = 0x45;
  ipt_be16(ip + 2, 1500);
  ip[8] = 64;
  ip[9] = 17;
  memcpy(ip + 12, ipt_server, 4);
  memset(ip + 16, 255, 4);
  ipt_be16(ip + 10, ipt_sum(ip, 20));
  ipt_be16(ip + 20, 12345);
  ipt_be16(ip + 22, 12346);
  ipt_be16(ip + 24, 1480);
  assert(!wifi_decode_data(&d, 2, full, sizeof(full)) &&
         net_ip_result()->rx_frames == before + 2);
  assert(!net_ip_result()->pbuf_used);
  net_ip_stop();
  assert(!wifi_decode_data(&d, 2, wire, n));
  assert(net_ip_result()->rx_frames == before + 2);
}

// Use the production session framing boundary and the real supplicant together.
static void serving_eapol_frames(void) {
  WifiConfig settings = config();
  WifiSession session;
  WifiAuth auth;
  Fake transport = {0};
  WifiLink radio = link(&transport);
  selected(&session, &settings);
  assert(init_auth(&auth, vector_pmk));
  assert(wifi_auth_set_ap(&auth, key_ap_rsn, sizeof(key_ap_rsn), NULL, 0));
  session.auth = &auth;
  session.link = &radio;
  session.ip_enabled = true;
  session.result.associated = true;
  session.result.stage = WIFI_EAPOL_WAIT;
  uint8_t wire[24 + 513] = {0};
  memcpy(wire + 2, mac, 6);
  memcpy(wire + 8, ap, 6);
  memcpy(wire + 16, (uint8_t[]){170, 170, 3, 0, 0, 0, 136, 142}, 8);
  const uint8_t *exchange[] = {vector_m1, key_full_m3};
  const size_t lengths[] = {sizeof(vector_m1), sizeof(key_full_m3)};
  for (unsigned step = 0; step < 2; ++step) {
    memcpy(wire + 24, exchange[step], lengths[step]);
    be16(wire + 14, 8 + lengths[step]);
    assert(wifi_decode_data(&session, 2, wire, 24 + lengths[step]) == WIFI_OK);
    while (wifi_auth_action(&auth)) {
      wifi_auth_action_done(&auth);
    }
  }
  assert(wifi_auth_ready(&auth));
  session.result.stage = FTP_SERVING;
  unsigned dropped = auth.dropped;
  for (size_t bytes = 0; bytes <= 513; ++bytes) {
    memset(wire + 24, 0, 513);
    be16(wire + 14, 8 + bytes);
    assert(wifi_decode_data(&session, 2, wire, 24 + bytes) == WIFI_OK);
    assert(auth.dropped == ++dropped && wifi_auth_ready(&auth));
    assert(auth.queued_keys == 2 && !wifi_auth_action(&auth));
    assert(session.result.stage == FTP_SERVING);
  }
  // A non-Key EAPOL packet must not be decoded as key diagnostics.
  memset(wire + 24, 0, 513);
  wire[24] = 2;
  wire[25] = 0;  // EAP-Packet, not EAPOL-Key.
  be16(wire + 26, 95);
  be16(wire + 14, 107);
  assert(wifi_decode_data(&session, 2, wire, 123) == WIFI_OK);
  assert(auth.dropped == ++dropped && wifi_auth_ready(&auth));
  assert(!session.result.descriptor && !session.result.key_info &&
         !session.result.key_length && !session.result.key_data_bytes);
  // Exercise every current stage and unknown values with both IP gates.
  const WifiSessionStage active[] = {
      WIFI_EAPOL_WAIT, WIFI_AUTH_TX, WIFI_AUTH_WAIT};
  const WifiSessionStage ip_active[] = {WIFI_M4_TX,
                                        WIFI_KEY_INSTALL,
                                        WIFI_DHCP_WAIT,
                                        WIFI_DHCP_BOUND,
                                        TCP_DIAG_WAIT,
                                        TCP_DIAG_RUN,
                                        WIFI_GROUP_UPDATE,
                                        FTP_SERVING,
                                        WIFI_STATIC_IP_WAIT,
                                        WIFI_STATIC_IP_READY};
  for (unsigned ip = 0; ip < 2; ++ip) {
    session.ip_enabled = ip;
    for (unsigned stage = 0; stage <= WIFI_STAGE_COUNT + 1; ++stage) {
      bool allowed = false;
      for (unsigned i = 0; i < sizeof(active) / sizeof(active[0]); ++i) {
        allowed |= stage == (unsigned)active[i];
      }
      for (unsigned i = 0; i < sizeof(ip_active) / sizeof(ip_active[0]); ++i) {
        allowed |= ip && stage == (unsigned)ip_active[i];
      }
      session.result.stage = (WifiSessionStage)stage;
      assert(wifi_decode_data(&session, 2, wire, 123) ==
             (allowed ? WIFI_OK : WIFI_EAPOL_FORMAT));
      dropped += allowed;
      assert(auth.dropped == dropped && wifi_auth_ready(&auth));
    }
  }
  // A later valid GTK exchange still reaches upstream and completes normally.
  session.result.stage = FTP_SERVING;
  memcpy(wire + 24, group_first, sizeof(group_first));
  be16(wire + 14, 8 + sizeof(group_first));
  assert(wifi_decode_data(&session, 2, wire, 24 + sizeof(group_first)) ==
         WIFI_OK);
  assert(auth.queued_keys == 3);
  while (wifi_auth_action(&auth)) {
    wifi_auth_action_done(&auth);
  }
  assert(wifi_auth_ready(&auth));
  wifi_auth_clear(&auth);
}

static void fuzz(void) {
  WifiConfig c = config();
  WifiSession d;
  Fake f = {0};
  WifiLink l = link(&f);
  uint32_t seed = 42;
  for (unsigned i = 0; i < 20000; ++i) {
    seed = 1664525 * seed + 1013904223;
    size_t n = seed % 2050;
    uint8_t *b = malloc(n ? n : 1);
    assert(b);
    for (size_t j = 0; j < n; ++j) {
      seed = 1664525 * seed + 1013904223;
      b[j] = (uint8_t)(seed >> 24);
    }
    WifiRsn r;
    (void)wifi_rsn_parse(b, n, &r);
    selected(&d, &c);
    d.link = &l;
    d.result.stage = (i & 1) ? WIFI_ASSOC_WAIT : WIFI_EAPOL_WAIT;
    d.result.associated = (i & 1) == 0;
    (void)wifi_decode_event(&d, b, n);
    (void)wifi_decode_data(&d, 2, b, n);
    wifi_observe_scan(&d, b, n);
    WifiConfig parsed;
    (void)wifi_parse_config((const char *)b, n, &parsed);
    free(b);
  }
}

static void legacy_selection(void) {
  const uint8_t *ies[] = {
      wifi_rsn_ie, wpa_tkip_ie, wpa_aes_ie, rsn_tkip_ie, NULL, NULL};
  const size_t lengths[] = {
      22, sizeof(wpa_tkip_ie), sizeof(wpa_aes_ie), sizeof(rsn_tkip_ie), 0, 0};
  for (unsigned configured = 0; configured < WIFI_SECURITY_COUNT;
       ++configured) {
    for (unsigned advertised = 0; advertised < WIFI_SECURITY_COUNT;
         ++advertised) {
      WifiConfig cfg = config();
      cfg.security = (WifiSecurity)configured;
      WifiSession session;
      wifi_prepare(&session, &cfg);
      uint8_t packet[128];
      (void)beacon(packet, rsn, sizeof(rsn));
      packet[28] = advertised == WIFI_SECURITY_OPEN ? 0 : 16;
      size_t bytes = 35;
      if (lengths[advertised]) {
        memcpy(packet + bytes, ies[advertised], lengths[advertised]);
        bytes += lengths[advertised];
      }
      wifi_observe_scan(&session, packet, bytes);
      assert(session.result.selected == (configured == advertised));
      if (configured == advertised && advertised < WIFI_SECURITY_WEP) {
        for (size_t truncated = 35; truncated < bytes; ++truncated) {
          wifi_prepare(&session, &cfg);
          wifi_observe_scan(&session, packet, truncated);
          assert(!session.result.selected);
        }
      }
      wifi_prepare(&session, &cfg);
      packet[28] ^= 16;
      wifi_observe_scan(&session, packet, bytes);
      unsigned toggled = advertised == WIFI_SECURITY_WEP ? WIFI_SECURITY_OPEN
                         : advertised == WIFI_SECURITY_OPEN
                             ? WIFI_SECURITY_WEP
                             : WIFI_SECURITY_COUNT;
      assert(session.result.selected == (configured == toggled));
    }
  }
  // Event bounds and policy: a valid MIC error is actionable only on TKIP.
  WifiConfig cfg = config();
  cfg.security = WIFI_SECURITY_WPA_TKIP;
  WifiSession session;
  wifi_prepare(&session, &cfg);
  session.result.associated = true;
  uint8_t mic[] = {9, 16, 1, 1};
  assert(wifi_decode_event(&session, mic, sizeof(mic)) == WIFI_OK &&
         session.tkip_mic_failure);
  for (size_t n = 0; n < sizeof(mic); ++n) {
    assert(wifi_decode_event(&session, mic, n) == WIFI_EVENT_FORMAT);
  }
  cfg.security = WIFI_SECURITY_WPA2_AES;
  assert(wifi_decode_event(&session, mic, sizeof(mic)) == WIFI_EVENT_FORMAT);
}

static void wep_integration(void) {
  for (unsigned size = 5; size <= 16; ++size) {
    if (size != 5 && size != 13 && size != 16) {
      continue;
    }
    for (unsigned index = 0; index < 4; ++index) {
      for (unsigned variant = 0; variant < 18; ++variant) {
        WifiConfig cfg = config();
        cfg.security = WIFI_SECURITY_WEP;
        cfg.wep_key_size = (uint8_t)size;
        cfg.wep_key_index = (uint8_t)index;
        cfg.wep_shared_auth = variant < 8 && (variant & 1) != 0;
        WifiSession session;
        wifi_prepare(&session, &cfg);
        ready(&session);
        uint8_t packet[128];
        (void)beacon(packet, rsn, sizeof(rsn));
        wifi_observe_scan(&session, packet, 35);
        assert(session.result.selected);
        WifiAuth auth;
        assert(wifi_auth_init(&auth, vector_pmk));
        assert(wifi_auth_security(&auth, WIFI_SECURITY_WEP));
        assert(wifi_auth_wep_key(&auth, vector_pmk, size, index));
        session.auth = &auth;
        session.ip_enabled = true;
        session.ip_seed = 42;
        Fake fake = {.wep = true,
                     .wep_shared = cfg.wep_shared_auth,
                     .wep_size = size,
                     .wep_index = index,
                     .full = true,
                     .auth_test = true,
                     .stream_error = variant == 4,
                     .wep_key_failure = variant == 2 ? 1 : 0,
                     .wep_key_credit_forever = variant == 5 || variant == 7,
                     .wep_key_credits = variant == 6 ? 3 : 0,
                     .wep_key_cancel = variant == 7,
                     .stall = variant == 8 || variant == 9 ? 1 : 0,
                     .cancel_after = variant == 9 ? 2 : 0,
                     .no_dhcp = variant == 3 || variant >= 10,
                     .stats_mode = variant >= 10 ? variant - 10 : 0};
        WifiLink live = link(&fake);
        live.transmit = transmit;
        live.tx_endpoint = 2;
        WifiSessionError result = wifi_session_run(&session, &live, NULL);
        assert(result == (variant >= 10                  ? WIFI_DHCP_TIMEOUT
                          : variant == 8                 ? WIFI_ASSOC_TIMEOUT
                          : variant == 9 || variant == 7 ? WIFI_CANCELLED
                          : variant == 5                 ? WIFI_CREDIT_TIMEOUT
                          : variant == 2 || variant == 4 ? WIFI_TRANSPORT
                          : variant == 3                 ? WIFI_DHCP_TIMEOUT
                                                         : WIFI_OK));
        assert(!fake.data_tx && !session.result.eapol_m1);
        assert(fake.streams == (variant == 4 ? 0 : 1));
        if (variant == 4) {
          assert(!fake.keys && !fake.connects && !fake.ip_tx);
        } else if (variant == 8 || variant == 9) {
          assert(fake.connects == 1 && !fake.wep_associated && !fake.keys &&
                 !fake.sync_data && !fake.ip_tx);
        } else if (fake.wep_key_failure || fake.wep_key_credit_forever) {
          assert(fake.connects == (fake.wep_shared ? 0 : 1) && !fake.ip_tx &&
                 !fake.keys);
        } else {
          assert(fake.connects && fake.keys == 1 && fake.ip_tx);
          if (variant == 6) {
            assert(fake.wep_key_attempts ==
                   4);  // Three credit stalls, one install.
          }
          const WifiTargetStats *stats = &session.result.target_stats;
          assert(stats->enabled);
          if (fake.stats_mode == 1) {
            // Never answered: retried with a growing pause, so fewer
            // requests than the four to six of the normal interval, and
            // sampling stays available for a later answer.
            assert(stats->requests == fake.stats_requests &&
                   stats->requests >= 2 && stats->requests <= 4 &&
                   stats->timeouts >= 2 &&
                   stats->requests - stats->timeouts <= 1 &&
                   stats->misses == stats->timeouts && !stats->reports &&
                   !stats->late_reports && !stats->disabled);
          } else if (fake.stats_mode == 6) {
            // Two lost replies pause the sampler; the next answer restores
            // signal reporting and clears the pause.
            assert(stats->timeouts == 2 && stats->reports &&
                   stats->requests == stats->reports + 2 && !stats->misses &&
                   !stats->late_reports && !stats->overdue &&
                   !stats->disabled && session.result.signal_valid &&
                   session.result.signal_dbm == -62);
          } else if (fake.stats_mode == 7) {
            // A reply after its deadline counts as a timeout and is then
            // still used; the normal interval resumes.
            assert(stats->timeouts == 1 && stats->late_reports == 1 &&
                   stats->reports == stats->requests && stats->reports >= 3 &&
                   stats->tx_packets == 5 * stats->reports && !stats->misses &&
                   !stats->overdue && !stats->disabled);
          } else if (fake.stats_mode == 2) {
            assert(stats->requests == 1 && stats->command_errors == 1 &&
                   stats->command_error == 1 && !stats->reports &&
                   stats->disabled && !session.result.command_error_valid);
          } else if (fake.stats_mode == 3) {
            assert(stats->requests == 1 && stats->invalid_reports == 1 &&
                   !stats->reports && stats->disabled);
          } else if (fake.stats_mode == 4 || fake.stats_mode == 5) {
            assert(!stats->requests && !stats->reports &&
                   stats->send_failures == fake.stats_requests &&
                   stats->send_failures >= 4 && stats->send_failures <= 6);
          } else {
            assert(stats->reports && stats->requests == stats->reports &&
                   stats->tx_packets == 5 * stats->reports &&
                   stats->rx_decrypt_errors == 7 * stats->reports);
            if (fake.no_dhcp) {
              assert(stats->reports >= 4 && stats->reports <= 6);
            }
          }
        }
        assert(!auth.result.initialized &&
               cleared(auth.actions, sizeof(auth.actions)));
      }
    }
  }
}

static void saved_put32(uint8_t *p, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) {
    p[i] = (uint8_t)(value >> (i * 8));
  }
}

static void target_stats_parser(void) {
  WifiConfig cfg = config();
  WifiSession session;
  // Offset by one byte to exercise unaligned wire input. Distinct values in
  // every word expose accidental use of another SDK's statistics layout.
  uint8_t storage[243] = {0};
  uint8_t *packet = storage + 1;
  le16(packet, 0x100b);
  for (unsigned offset = 0; offset < 216; offset += 4) {
    saved_put32(packet + 2 + offset, offset + 1);
  }
  le16(packet + 2 + 0xcc, (uint16_t)-62);
  for (size_t bytes = 2; bytes < 240; ++bytes) {
    wifi_prepare(&session, &cfg);
    ready(&session);
    WifiTargetStats *stats = &session.result.target_stats;
    stats->enabled = stats->pending = true;
    stats->requests = 1;
    session.clock_ms = 12345;
    session.result.associated = true;
    assert(wifi_decode_event(&session, packet, bytes) == WIFI_OK);
    bool valid = bytes >= 215 && bytes <= 218;
    assert(stats->reports == valid && stats->invalid_reports == !valid &&
           !stats->pending && stats->disabled == !valid);
    assert(session.result.signal_valid == valid);
    if (valid) {
      assert(stats->beacon_rssi == -62 && session.result.signal_dbm == -62 &&
             session.result.signal_ms == 12345);
      assert(stats->tx_packets == 13 && stats->tx_failed == 85 &&
             stats->tx_retries == 89 && stats->rx_packets == 101 &&
             stats->rx_errors == 137 && stats->rx_crc_errors == 141 &&
             stats->rx_key_misses == 145 && stats->rx_decrypt_errors == 149 &&
             stats->last_report_ms == 12345);
      assert(wifi_decode_event(&session, packet, bytes) == WIFI_OK);
      assert(stats->reports == 1 && stats->tx_packets == 13);
      stats->pending = true;
      stats->tx_packets = UINT32_MAX - 1;
      assert(wifi_decode_event(&session, packet, bytes) == WIFI_OK);
      assert(stats->tx_packets == UINT32_MAX && stats->reports == 2 &&
             stats->rx_decrypt_errors == 298);
      // The reply owed to a timed-out request is accepted once, clears the
      // retry pause and resumes the normal interval.
      stats->overdue = true;
      stats->misses = 3;
      session.stats_next_ms = 0;
      assert(wifi_decode_event(&session, packet, bytes) == WIFI_OK);
      assert(stats->reports == 3 && stats->late_reports == 1 &&
             !stats->overdue && !stats->misses && !stats->disabled &&
             session.stats_next_ms == 12345 + 5000);
      assert(wifi_decode_event(&session, packet, bytes) == WIFI_OK);
      assert(stats->reports == 3 && stats->late_reports == 1);
    } else {
      // A late reply with an unsupported layout still disables sampling.
      wifi_prepare(&session, &cfg);
      ready(&session);
      stats->enabled = stats->overdue = true;
      stats->requests = 1;
      assert(wifi_decode_event(&session, packet, bytes) == WIFI_OK);
      assert(stats->invalid_reports == 1 && stats->disabled &&
             !stats->overdue && !stats->reports && !stats->late_reports);
    }
  }
  // None or one miss keeps the five-second interval; further consecutive
  // misses double the pause up to five minutes, without overflow.
  assert(wifi_stats_retry_ms(0) == 5000 && wifi_stats_retry_ms(1) == 5000 &&
         wifi_stats_retry_ms(2) == 10000 && wifi_stats_retry_ms(3) == 20000 &&
         wifi_stats_retry_ms(6) == 160000 && wifi_stats_retry_ms(7) == 300000 &&
         wifi_stats_retry_ms(8) == 300000 &&
         wifi_stats_retry_ms(UINT8_MAX) == 300000 &&
         wifi_stats_retry_ms(~0u) == 300000);
  // Only associated, in-range signed beacon samples may update the UI cache.
  const int readings[] = {-32768, -128, -127, -75, -1, 0, 1, 32767};
  for (unsigned i = 0; i < sizeof(readings) / sizeof(readings[0]); ++i) {
    for (unsigned associated = 0; associated < 2; ++associated) {
      wifi_prepare(&session, &cfg);
      ready(&session);
      session.result.associated = associated;
      session.result.target_stats.pending = true;
      session.clock_ms = UINT32_MAX - 100;
      le16(packet + 2 + 0xcc, (uint16_t)readings[i]);
      assert(wifi_decode_event(&session, packet, 218) == WIFI_OK);
      bool valid = associated && readings[i] >= -127 && readings[i] < 0;
      assert(session.result.signal_valid == valid);
      assert(session.result.target_stats.beacon_rssi == readings[i]);
      if (valid) {
        assert(session.result.signal_dbm == readings[i] &&
               session.result.signal_ms == UINT32_MAX - 100);
        session.result.target_stats.pending = true;
        session.clock_ms = 30;
        le16(packet + 2 + 0xcc, 0);
        assert(wifi_decode_event(&session, packet, 218) == WIFI_OK);
        assert(session.result.signal_ms == UINT32_MAX - 100);
      }
    }
  }
  wifi_prepare(&session, &cfg);
  session.result.target_stats.pending = true;
  assert(wifi_decode_event(&session, packet, 218) == WIFI_OK);
  assert(session.result.target_stats.invalid_reports == 1);  // Unknown profile.
  uint8_t error[] = {5, 16, 16, 0, 1};
  assert(wifi_decode_event(&session, error, sizeof(error)) == WIFI_WMI_ERROR);
  session.result.target_stats.enabled = true;
  session.result.target_stats.requests = 1;
  session.result.target_stats.overdue = true;
  assert(wifi_decode_event(&session, error, sizeof(error)) == WIFI_OK);
  assert(session.result.target_stats.disabled &&
         !session.result.target_stats.overdue);
  error[2] = 0x16;
  assert(wifi_decode_event(&session, error, sizeof(error)) == WIFI_WMI_ERROR);
}
static void saved_checksum(uint8_t *block) {
  uint16_t crc = 0;
  for (size_t i = 4; i < 0x414; ++i) {
    crc ^= block[i];
    for (unsigned bit = 0; bit < 8; ++bit) {
      crc = (uint16_t)((crc >> 1) ^ (crc & 1 ? 0xa001 : 0));
    }
  }
  le16(block + 2, crc);
}
static void saved_profile_parser(void) {
  uint8_t *config = calloc(1, SYSTEM_CONFIG_SIZE);
  assert(config);
  le16(config, 3);
  le16(config + 2, 0x455c);
  for (unsigned i = 0; i < 3; ++i) {
    uint8_t *entry = config + 4 + i * 12;
    saved_put32(entry, 0x80000 + i);
    saved_put32(entry + 4, 0x455c + i * 0xc00);
    le16(entry + 8, 0xc00);
    uint8_t *block = config + 0x455c + i * 0xc00;
    block[4] = block[5] = 1;
    memcpy(block + 8, "AP!", 3);
    block[8 + 2] += (uint8_t)i;
    block[4 + 0x24] = 3;
    block[4 + 0x25] = 7;
    memset(block + 4 + 0x68, i + 1, 32);
    block[0x340] = 1;
    saved_checksum(block);
  }
  SavedNetworks saved;
  assert(!saved_networks_parse(config, SYSTEM_CONFIG_SIZE, &saved));
  assert(saved.count == 3 && !saved.skipped && saved.selected == 3);
  assert(saved.networks[2].pmk[0] == 3 && saved.networks[2].slot == 3);
  uint8_t *block = config + 0x455c;
  block[0x340] = 0;
  memcpy(block + 0x344, (uint8_t[]){192, 0, 2, 42}, 4);
  memcpy(block + 0x348, (uint8_t[]){192, 0, 2, 1}, 4);
  memcpy(block + 0x34c, (uint8_t[]){255, 255, 255, 0}, 4);
  saved_checksum(block);
  assert(!saved_networks_parse(config, SYSTEM_CONFIG_SIZE, &saved));
  assert(saved.networks[0].ip.manual && !saved.networks[1].ip.manual);
  assert(saved.networks[0].ip.address[3] == 42);
  memcpy(block + 0xac, block + 4, 0x88);
  block[0xae] = 1;
  block[0xac + 0x68] = 99;
  saved_checksum(block);
  assert(!saved_networks_parse(config, SYSTEM_CONFIG_SIZE, &saved));
  assert(saved.count == 4 && saved.networks[1].record == 1 &&
         saved.networks[1].pmk[0] == 99);
  assert(saved.networks[1].ip.manual && saved.networks[1].ip.address[3] == 42);
  // All saved security types retain paired addressing and the exact key form.
  for (unsigned type = 0; type <= 7; ++type) {
    block[4 + 0x25] = (uint8_t)type;
    memset(block + 4 + 0x68, 0, 32);
    unsigned key_size = type == 1 ? 5 : type == 2 ? 13 : type == 3 ? 16 : 32;
    for (unsigned i = 0; i < key_size; ++i) {
      block[4 + 0x68 + i] = (uint8_t)(17 * i);
    }
    saved_checksum(block);
    assert(!saved_networks_parse(config, SYSTEM_CONFIG_SIZE, &saved));
    assert(saved.count == 4 && saved.networks[0].ip.manual);
    if (!type) {
      assert(saved.networks[0].wifi.security == WIFI_SECURITY_OPEN);
      assert(cleared(saved.networks[0].pmk, 32) &&
             cleared(saved.networks[0].wep_key, 16));
    } else if (type <= 3) {
      assert(saved.networks[0].wifi.security == WIFI_SECURITY_WEP);
      assert(saved.networks[0].wifi.wep_key_size == key_size &&
             !saved.networks[0].wifi.wep_key_index);
      assert(!saved.networks[0].wifi.wep_shared_auth &&
             cleared(saved.networks[0].pmk, 32));
      assert(!memcmp(saved.networks[0].wep_key, block + 4 + 0x68, key_size));
    } else {
      const WifiSecurity modes[] = {WIFI_SECURITY_WPA_TKIP,
                                    WIFI_SECURITY_WPA2_TKIP,
                                    WIFI_SECURITY_WPA_AES,
                                    WIFI_SECURITY_WPA2_AES};
      assert(saved.networks[0].wifi.security == modes[type - 4]);
      assert(!memcmp(saved.networks[0].pmk, block + 4 + 0x68, 32));
    }
  }
  // Every slot may contain two records. Raw WEP keys are length-delimited,
  // including an all-zero key; stale text at 0x28 must never become the key.
  for (unsigned type = 1; type <= 3; ++type) {
    const unsigned key_size = type == 1 ? 5 : type == 2 ? 13 : 16;
    for (unsigned slot = 0; slot < 3; ++slot) {
      uint8_t *profile_block = config + 0x455c + slot * 0xc00;
      profile_block[0x340] = 0;
      memcpy(profile_block + 0x344, (uint8_t[]){192, 0, 2, 40 + slot}, 4);
      memcpy(profile_block + 0x348, (uint8_t[]){192, 0, 2, 1}, 4);
      memcpy(profile_block + 0x34c, (uint8_t[]){255, 255, 255, 0}, 4);
      for (unsigned record = 0; record < 2; ++record) {
        uint8_t *network = profile_block + (record ? 0xac : 4);
        memset(network, 0, 0xa8);
        network[0] = network[1] = 1;
        network[2] = (uint8_t)record;
        network[0x24] = 32;
        memset(network + 4, 'a' + slot * 2 + record, 32);
        network[0x25] = (uint8_t)type;
        memset(network + 0x28, 'x', 64);
      }
      saved_checksum(profile_block);
    }
    assert(!saved_networks_parse(config, SYSTEM_CONFIG_SIZE, &saved));
    assert(saved.count == SAVED_NETWORK_MAX && !saved.skipped);
    for (unsigned i = 0; i < saved.count; ++i) {
      const SavedNetwork *profile = &saved.networks[i];
      assert(profile->slot == i / 2 + 1 && profile->record == i % 2);
      assert(profile->wifi.ssid_length == 32);
      assert(profile->wifi.ssid[31] == 'a' + i);
      assert(profile->wifi.wep_key_size == key_size);
      assert(cleared(profile->wep_key, sizeof(profile->wep_key)));
      assert(cleared(profile->pmk, sizeof(profile->pmk)));
      assert(profile->ip.manual && profile->ip.address[3] == 40 + i / 2);
    }
    // Nonzero padding after the type-defined key is an unsupported encoding.
    block[4 + 0x68 + key_size] = 1;
    saved_checksum(block);
    assert(!saved_networks_parse(config, SYSTEM_CONFIG_SIZE, &saved));
    assert(saved.count == SAVED_NETWORK_MAX - 1 && saved.skipped == 1);
    assert(saved.networks[0].slot == 1 && saved.networks[0].record == 1);
  }
  // Restore the secondary slots to one live record for the checks below.
  for (unsigned slot = 1; slot < 3; ++slot) {
    uint8_t *profile_block = config + 0x455c + slot * 0xc00;
    profile_block[0xac] = 0;
    saved_checksum(profile_block);
  }
  block[4 + 0x25] = 2;
  block[4 + 0x68 + 31] = 1;
  saved_checksum(block);
  assert(!saved_networks_parse(config, SYSTEM_CONFIG_SIZE, &saved) &&
         saved.skipped == 1);
  block[0x340] = 1;
  block[4 + 0x25] = 0;  // Explicit open record ignores stale key bytes.
  block[0xac + 1] = 0;  // Disabled WPS alternative.
  saved_checksum(block);
  assert(!saved_networks_parse(config, SYSTEM_CONFIG_SIZE, &saved));
  assert(saved.count == 3 && !saved.skipped);
  assert(saved.networks[0].wifi.security == WIFI_SECURITY_OPEN);
  block[2] ^= 1;
  assert(!saved_networks_parse(config, SYSTEM_CONFIG_SIZE, &saved));
  assert(saved.count == 2 && saved.skipped == 1);
  saved_put32(config + 16, 0x80000);  // Duplicate slot descriptor.
  assert(saved_networks_parse(config, SYSTEM_CONFIG_SIZE, &saved) ==
         SYSTEM_SAVE_FORMAT);
  assert(cleared(&saved, sizeof(saved)));
  saved_put32(config + 16, 0x80001);
  saved_put32(config + 8, 0xfffffff0);  // Overflowing offset.
  assert(saved_networks_parse(config, SYSTEM_CONFIG_SIZE, &saved) ==
         SYSTEM_SAVE_FORMAT);
  free(config);
}

static void open_integration(void) {
  for (unsigned scenario = 0; scenario < 6; ++scenario) {
    WifiConfig cfg = config();
    cfg.security = WIFI_SECURITY_OPEN;
    WifiSession session;
    wifi_prepare(&session, &cfg);
    ready(&session);
    uint8_t packet[128];
    (void)beacon(packet, rsn, sizeof(rsn));
    packet[28] = 0;
    wifi_observe_scan(&session, packet, 35);
    assert(session.result.selected && !session.ap_rsn_bytes);
    WifiAuth auth;
    assert(wifi_auth_init(&auth, (uint8_t[32]){0}));
    assert(wifi_auth_security(&auth, WIFI_SECURITY_OPEN));
    session.auth = &auth;
    session.ip_enabled = true;
    session.ip_seed = 42;
    FtpConfig ftp = {.user = "fixture",
                     .password = "test-only",
                     .port = 2121,
                     .first = 50010,
                     .last = 50073,
                     .sessions = 1};
    FtpIo io = {.begin = no_fs_begin, .poll = no_fs_poll};
    session.ftp_config = &ftp;
    session.ftp_storage = &io;
    if (scenario == 1) {
      session.ip_config = (NetIpConfig){.manual = true,
                                        .address = {192, 0, 2, 42},
                                        .netmask = {255, 255, 255, 0}};
    }
    Fake fake = {.open = true,
                 .full = true,
                 .auth_test = true,
                 .ftp_test = true,
                 .no_dhcp = scenario == 2,
                 .stall = scenario == 3   ? 1
                          : scenario == 4 ? 3
                                          : 0,
                 .cancel_after = scenario == 5 ? 2 : 0};
    WifiLink live = link(&fake);
    live.transmit = transmit;
    live.tx_endpoint = 2;
    WifiSessionError expected = scenario == 2   ? WIFI_DHCP_TIMEOUT
                                : scenario == 3 ? WIFI_ASSOC_TIMEOUT
                                : scenario == 4 ? WIFI_DISCONNECTED
                                                : WIFI_CANCELLED;
    assert(wifi_session_run(&session, &live, NULL) == expected);
    assert(!fake.keys && !fake.data_tx && !fake.sync_data && !fake.m4);
    assert(!auth.result.key_mask && !auth.result.keys_ready);
    assert(!session.result.eapol_m1 && !session.result.eapol_frames);
    if (scenario < 2) {
      assert(session.result.stage == FTP_SERVING && fake.ftp_polls == 3);
      assert(session.result.ignored_data && fake.ip_tx);
      assert(session.result.target_stats.reports &&
             session.result.signal_valid && session.result.signal_dbm == -62);
    }
    assert(ftp_server_drained() && !net_ip_result()->mem_used &&
           !net_ip_result()->tcp_listen_used && !auth.result.initialized);
  }
}

static void saved_network_selection(void) {
  SavedNetworks saved = {.count = 3, .selected = 3};
  for (unsigned i = 0; i < saved.count; ++i) {
    saved.networks[i].wifi.ssid_length = 3;
    memcpy(saved.networks[i].wifi.ssid, "AP!", 3);
    saved.networks[i].wifi.ssid[2] += (uint8_t)i;
    saved.networks[i].pmk[0] = (uint8_t)(i + 1);
  }
  WifiConfig wildcard = {0};
  WifiSession connection;
  wifi_prepare(&connection, &wildcard);
  ready(&connection);
  uint8_t packet[128];
  size_t bytes = beacon(packet, rsn, sizeof(rsn));
  // A valid anonymous beacon cannot inherit any configured SSID. Neither can
  // a zero-filled hidden name of the same length as a configured network.
  packet[31] = 0;
  memmove(packet + 32, packet + 35, bytes - 35);
  saved_networks_observe(&saved, &connection, packet, bytes - 3);
  assert(!connection.result.selected && saved.selected == saved.count);
  bytes = beacon(packet, rsn, sizeof(rsn));
  memset(packet + 32, 0, 3);
  saved_networks_observe(&saved, &connection, packet, bytes);
  assert(!connection.result.selected && saved.selected == saved.count);
  bytes = beacon(packet, rsn, sizeof(rsn));
  packet[34] = '#';
  saved_networks_observe(&saved, &connection, packet, bytes);
  assert(saved.selected == 2 && connection.result.selected);
  packet[34] = '!';  // Same RSSI, earlier slot, arriving later.
  saved_networks_observe(&saved, &connection, packet, bytes);
  assert(saved.selected == 0);
  packet[34] = '"';
  le16(packet + 6, (uint16_t)-20);
  saved_networks_observe(&saved, &connection, packet, bytes);
  assert(saved.selected == 1 && connection.result.selected_rssi == -20);
  assert(saved.scan[1].eligible_events == 1 && saved.scan[1].peak_rssi == -20);
  assert(saved.networks[saved.selected].pmk[0] == 2);
  packet[34] = '!';
  le16(packet + 6,
       (uint16_t)-30);  // Weaker earlier slot cannot change the key.
  saved_networks_observe(&saved, &connection, packet, bytes);
  assert(saved.selected == 1 && connection.result.selected_rssi == -20);
  assert(saved.scan[0].eligible_events == 2 && saved.scan[0].peak_rssi >= -30);
  SavedNetworkScan before_rejected[SAVED_NETWORK_MAX];
  memcpy(before_rejected, saved.scan, sizeof(before_rejected));
  packet[28] = 0;  // Stronger open AP cannot replace a WPA2 selection.
  le16(packet + 6, (uint16_t)-10);
  saved_networks_observe(&saved, &connection, packet, bytes);
  assert(saved.selected == 1 && connection.result.selected_rssi == -20);
  assert(connection.config == &wildcard && connection.result.mac_seen);
  assert(!memcmp(before_rejected, saved.scan, sizeof(before_rejected)));
  saved.selected = saved.count;
  wifi_prepare(&connection, &wildcard);
  saved_networks_observe(&saved, &connection, packet, bytes);
  assert(!connection.result.selected && saved.selected == saved.count);
  // Many interleaved valid advertisements, including lower-slot/weaker and
  // equal-RSSI events: credentials must describe the actual chosen BSSID.
  packet[28] = 16;
  memset(saved.scan, 0, sizeof(saved.scan));
  unsigned observed[SAVED_NETWORK_MAX] = {0};
  int peak[SAVED_NETWORK_MAX] = {0};
  unsigned seed = 17, expected_slot = saved.count;
  int expected_strength = -1000;
  for (unsigned event = 0; event < 500; ++event) {
    seed = seed * 1664525u + 1013904223u;
    unsigned slot = seed % saved.count;
    int strength = -90 + (int)((seed >> 8) % 60);
    packet[34] = (uint8_t)('!' + slot);
    packet[13] = (uint8_t)(10 + slot);
    le16(packet + 6, (uint16_t)strength);
    if (strength > expected_strength ||
        (strength == expected_strength && slot < expected_slot)) {
      expected_strength = strength;
      expected_slot = slot;
    }
    if (!observed[slot] || strength > peak[slot]) {
      peak[slot] = strength;
    }
    ++observed[slot];
    saved_networks_observe(&saved, &connection, packet, bytes);
    for (unsigned candidate = 0; candidate < saved.count; ++candidate) {
      assert(saved.scan[candidate].eligible_events == observed[candidate]);
      assert(saved.scan[candidate].peak_rssi == peak[candidate]);
    }
    assert(saved.selected == expected_slot);
    assert(connection.result.selected_rssi == expected_strength);
    assert(connection.bssid[5] == 10 + expected_slot);
    assert(saved.networks[saved.selected].pmk[0] == expected_slot + 1);
  }
}

// Advertise the exact configured mode through the real beacon parser. Distinct
// BSSIDs/keys make accidental cross-profile metadata replacement observable.
static void saved_beacon(SavedNetworks *saved,
                         WifiSession *connection,
                         unsigned profile,
                         int16_t strength) {
  const uint8_t *ies[] = {
      wifi_rsn_ie, wpa_tkip_ie, wpa_aes_ie, rsn_tkip_ie, NULL, NULL};
  const size_t lengths[] = {
      22, sizeof(wpa_tkip_ie), sizeof(wpa_aes_ie), sizeof(rsn_tkip_ie), 0, 0};
  uint8_t packet[128];
  (void)beacon(packet, rsn, sizeof(rsn));
  unsigned security = saved->networks[profile].wifi.security;
  // Mix visible beacons and directed probe responses in the same ranking test.
  packet[4] = (profile & 1) ? 1 : 2;
  size_t bytes = 35;
  if (lengths[security]) {
    memcpy(packet + bytes, ies[security], lengths[security]);
    bytes += lengths[security];
  }
  packet[28] = security == WIFI_SECURITY_OPEN ? 0 : 16;
  packet[34] = (uint8_t)('!' + profile);
  packet[13] = (uint8_t)(10 + profile);
  le16(packet + 6, (uint16_t)strength);
  saved_networks_observe(saved, connection, packet, bytes);
}

static void saved_network_fallback(void) {
  SavedNetworks saved = {.count = 6, .selected = 6};
  for (unsigned i = 0; i < saved.count; ++i) {
    saved.networks[i].wifi = config();
    saved.networks[i].wifi.security = (WifiSecurity)i;
    saved.networks[i].wifi.ssid[2] = (uint8_t)('!' + i);
    saved.networks[i].pmk[0] = (uint8_t)(i + 1);
    saved.networks[i].ip.address[3] = (uint8_t)(20 + i);
  }
  const unsigned expected[] = {3, 0, 2, 1, 4, 5};
  WifiConfig wildcard = {0};
  WifiSession connection;
  // Strong WEP loses to WPA; strong WPA loses to either WPA2 cipher. RSSI
  // decides between AES/TKIP of the same generation. Scan order is irrelevant.
  for (unsigned reverse = 0; reverse < 2; ++reverse) {
    memset(saved.failure_order, 0, sizeof(saved.failure_order));
    for (unsigned attempt = 0; attempt < 30; ++attempt) {
      saved.selected = saved.count;
      wifi_prepare(&connection, &wildcard);
      for (unsigned event = 0; event < saved.count; ++event) {
        unsigned i = reverse ? saved.count - event - 1 : event;
        saved_beacon(&saved, &connection, i, (int16_t)(-90 + 10 * i));
      }
      unsigned chosen = expected[attempt % 6];
      assert(saved.selected == chosen);
      assert(connection.bssid[5] == 10 + chosen);
      assert(connection.result.selected_rssi == -90 + (int)chosen * 10);
      assert(connection.config == &wildcard);
      assert(saved.networks[chosen].pmk[0] == chosen + 1);
      assert(saved.networks[chosen].ip.address[3] == 20 + chosen);
      saved_networks_result(&saved, WIFI_AUTH_FAILED, false);
      assert(saved.failure_order[chosen] <= saved.count);
    }
  }
  // A success restores its security priority even after later link loss.
  saved.selected = 4;
  saved_networks_result(&saved, NET_IP_LOST, true);
  assert(!saved.failure_order[4]);
  saved.selected = saved.count;
  wifi_prepare(&connection, &wildcard);
  saved_beacon(&saved, &connection, 3, -10);
  saved_beacon(&saved, &connection, 4, -90);
  assert(saved.selected == 4);  // Unfailed WEP beats failed WPA2.
  saved_networks_result(&saved, WIFI_DHCP_TIMEOUT, false);
  // An absent oldest failed profile cannot block visible candidates, and a
  // sole failed profile remains retryable indefinitely (no exclusion timeout).
  for (unsigned attempt = 0; attempt < 1000; ++attempt) {
    saved.selected = saved.count;
    wifi_prepare(&connection, &wildcard);
    saved_beacon(&saved, &connection, 0, -80);
    assert(saved.selected == 0 && connection.result.selected);
    saved_networks_result(&saved, WIFI_ASSOC_TIMEOUT, false);
    assert(saved.failure_order[0] == saved.count);
  }
  uint8_t history[SAVED_NETWORK_MAX];
  memcpy(history, saved.failure_order, sizeof(history));
  saved_networks_result(&saved, WIFI_CANCELLED, false);
  saved_networks_result(&saved, WIFI_TRANSPORT, false);
  saved_networks_result(&saved, WIFI_ARGUMENT, false);
  assert(!memcmp(history, saved.failure_order, sizeof(history)));
  saved.selected = saved.count;  // Empty scan has no profile to penalize.
  saved_networks_result(&saved, WIFI_AUTH_TIMEOUT, false);
  assert(!memcmp(history, saved.failure_order, sizeof(history)));
  saved.selected = 0;
  saved_networks_result(&saved, WIFI_CANCELLED, true);
  assert(!saved.failure_order[0]);
  saved.selected = saved.count;
  wifi_prepare(&connection, &wildcard);
  saved_beacon(&saved, &connection, 4, -10);
  saved_beacon(&saved, &connection, 0, -90);
  assert(saved.selected == 0);
}

int main(void) {
  legacy_selection();
  saved_profile_parser();
  saved_network_selection();
  saved_network_fallback();
  rsn_tests();
  selection_tests();
  state_tests();
  frame_tests();
  disconnect_tests();
  auth_tests();
  wrong_key_tests();
  dhcp_tests();
  group_tests();
  static_ip_tests();
  config_tests();
  ftp_poll_budget();
  ftp_stage_input();
  serving_eapol_frames();
  wep_integration();
  open_integration();
  target_stats_parser();
  fuzz();
  puts(
      "Wi-Fi host: RSN/association/EAPOL bounds, fail-closed profile, "
      "deadlines/cancel/credit tests and 20000 fuzz inputs passed");
}
