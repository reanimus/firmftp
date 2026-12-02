/* SPDX-License-Identifier: GPL-3.0-only
 * Platform adapter only. WPA replay/MIC/key-data/rekey decisions are upstream.
 */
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
const uint8_t wifi_rsn_ie[22] = {48, 20,  1, 0, 0, 15, 172, 4,   1, 0, 0,
                                 15, 172, 4, 1, 0, 0,  15,  172, 2, 0, 0};
size_t wifi_security_ie(WifiSecurity security, uint8_t out[24]) {
  if (!out || (unsigned)security >= WIFI_SECURITY_WEP) {
    return 0;
  }
  bool wpa1 = wifi_security_wpa1(security);
  uint8_t cipher = wifi_security_tkip(security) ? 2 : 4;
  if (wpa1) {
    const uint8_t ie[24] = {221, 22, 0, 0x50, 0xf2, 1, 1, 0, 0, 0x50, 0xf2, 0,
                            1,   0,  0, 0x50, 0xf2, 0, 1, 0, 0, 0x50, 0xf2, 2};
    memcpy(out, ie, sizeof(ie));
    out[11] = out[17] = cipher;
    return sizeof(ie);
  }
  memcpy(out, wifi_rsn_ie, sizeof(wifi_rsn_ie));
  out[7] = out[13] = cipher;
  return sizeof(wifi_rsn_ie);
}

bool wifi_auth_security(WifiAuth *auth, WifiSecurity security) {
  if (!auth || !auth->result.initialized || auth->sm || auth->action_count ||
      (unsigned)security >= WIFI_SECURITY_COUNT) {
    return false;
  }
  auth->security = security;
  return true;
}

static void fail(WifiAuth *auth) {
  auth->failed = true;
  auth->result.error = WIFI_AUTH_STATE;
}

static void state_set(void *ctx, enum wpa_states state) {
  WifiAuth *auth = ctx;
  auth->state = state;
  if (state == WPA_4WAY_HANDSHAKE) {
    auth->result.m1_seen = true;
  }
  if (state == WPA_COMPLETED) {
    auth->completed = true;
    auth->result.keys_ready = true;
    auth->result.m3_verified = true;
  }
}

static enum wpa_states state_get(void *ctx) {
  return (enum wpa_states)((WifiAuth *)ctx)->state;
}

static void deauthenticate(void *ctx, u16 reason) {
  (void)reason;
  fail(ctx);
}

static void reconnect(void *ctx) {
  fail(ctx);
} /* The service loop owns reconnection policy. */
static void *network_ctx(void *ctx) {
  return ctx;
}

static int bssid(void *ctx, u8 *out) {
  memcpy(out, ((WifiAuth *)ctx)->ap, 6);
  return 0;
}

static int beacon(void *ctx) {
  (void)ctx;
  return 0;
} /* Actual AP IEs were installed before RX. */
static int mlme_protection(void *ctx,
                           const u8 *addr,
                           int protection,
                           int type) {
  (void)ctx;
  (void)addr;
  (void)protection;
  (void)type;
  return -1;
} /* No native MLME operation; upstream treats it as optional. */
static void cancel_auth_timeout(void *ctx) {
  (void)ctx;
} /* Outer independent 6s deadline owns authentication. */
static u8 *alloc_eapol(
    void *ctx, u8 type, const void *data, u16 n, size_t *bytes, void **pos) {
  (void)ctx;
  if (n > 508) {
    return NULL;
  }
  *bytes = n + 4u;
  uint8_t *p = os_zalloc(*bytes);
  if (!p) {
    return NULL;
  }
  p[0] = 2;
  p[1] = type;
  WPA_PUT_BE16(p + 2, n);
  *pos = p + 4;
  if (data) {
    memcpy(p + 4, data, n);
  }
  return p;
}

static WifiAuthAction *allocate_action(WifiAuth *auth, WifiActionKind kind) {
  if (auth->failed || auth->action_count == 8) {
    fail(auth);
    return NULL;
  }
  WifiAuthAction *action =
      &auth->actions[(auth->action_head + auth->action_count++) % 8];
  memset(action, 0, sizeof(*action));
  action->kind = kind;
  auth->result.reply_pending = true;
  return action;
}

static int send_packet(
    void *ctx, const u8 *dest, u16 proto, const u8 *p, size_t n) {
  WifiAuth *auth = ctx;
  if (proto != 0x888e || memcmp(dest, auth->ap, 6) || n < 4 || n > 512) {
    fail(auth);
    return -1;
  }
  WifiAuthAction *action = allocate_action(auth, WIFI_ACTION_TX);
  if (!action) {
    return -1;
  }
  action->bytes = (uint16_t)n;
  memcpy(action->data, p, n);
  ++auth->queued_tx;
  return 0;
}

static int set_key(void *ctx,
                   int link,
                   enum wpa_alg alg,
                   const u8 *addr,
                   int idx,
                   int tx,
                   const u8 *seq,
                   size_t sn,
                   const u8 *key,
                   size_t kn,
                   enum key_flag flags) {
  WifiAuth *auth = ctx;
  (void)tx;
  // Upstream explicitly permits drivers to reject its optional RX-only
  // preinstallation, then requests ordinary RX/TX installation after M4.
  if (flags == KEY_FLAG_PAIRWISE_NEXT) {
    return -1;
  }
  // NWM/Calico cipher enums are sequential (TKIP=3, AES=4), unlike Linux.
  bool tkip = wifi_security_tkip(auth->security);
  if (link != -1 || alg != (tkip ? WPA_ALG_TKIP : WPA_ALG_CCMP) ||
      kn != (tkip ? 32u : 16u) || !key || sn > 8 || (!seq && sn) || idx < 0 ||
      idx > 3 ||
      (flags != KEY_FLAG_PAIRWISE_RX_TX && flags != KEY_FLAG_GROUP_RX)) {
    fail(auth);
    return -1;
  }
  bool group = (flags & KEY_FLAG_GROUP) != 0;
  if (!group && (!addr || memcmp(addr, auth->ap, 6) || idx != 0)) {
    fail(auth);
    return -1;
  }
  WifiAuthAction *action = allocate_action(auth, WIFI_ACTION_KEY);
  if (!action) {
    return -1;
  }
  action->group = group;
  action->bytes = 51;
  action->data[0] = (uint8_t)idx;
  action->data[1] = tkip ? 3 : 4;
  action->data[2] = group ? 1 : 0;
  action->data[3] = (uint8_t)kn;
  if (seq) {
    memcpy(action->data + 4, seq, sn);
  }
  // TKIP driver bytes are TK, station Tx MIC, station Rx MIC. Upstream already
  // swaps the authenticator's MIC order for both PTK and GTK. Calico's WpaKey
  // holds the unswapped PRF/GTK bytes, so its driver needs a swap that we do
  // not.
  memcpy(action->data + 12, key, kn);
  action->data[44] = 3;
  if (!group) {
    memcpy(action->data + 45, addr, 6);
  }
  ++auth->queued_keys;
  return 0;
}

bool wifi_auth_wep_key(WifiAuth *auth,
                       const uint8_t *key,
                       size_t size,
                       unsigned index) {
  if (!auth || !auth->result.initialized ||
      auth->security != WIFI_SECURITY_WEP || auth->sm || auth->action_count ||
      auth->failed || auth->completed || (owner && owner != auth) || !key ||
      index > 3 || (size != 5 && size != 13 && size != 16)) {
    return false;
  }
  // Native NWM skips empty WEP slots. Configure only the user's selected key;
  // the DSi-derived four-slot filler experiment did not restore 3DS traffic.
  WifiAuthAction *action = allocate_action(auth, WIFI_ACTION_KEY);
  if (!action) {
    return false;
  }
  owner = auth;
  action->group = true;
  action->bytes = 51;
  action->data[0] = (uint8_t)index;
  action->data[1] = 2;  // NWM WEP cipher, not the Linux bitmask.
  action->data[2] = 3;  // GROUP | TX.
  action->data[3] = (uint8_t)size;
  memcpy(action->data + 12, key, size);
  action->data[44] = 3;  // Initialize transmit/receive sequence counters.
  ++auth->queued_keys;
  return true;
}

void wifi_auth_mic_failure(WifiAuth *auth, bool pairwise) {
  if (auth && auth->sm && !auth->failed && wifi_security_tkip(auth->security)) {
    wpa_sm_key_request(auth->sm, 1, pairwise);
  }
}

static int seed(void *ctx, unsigned char *out, size_t n) {
  WifiAuth *auth = ctx;
  if (n != 32 || auth->seed_used) {
    return -1;
  }
  auth->seed_used = true;
  memcpy(out, auth->secret.snonce, 32);
  wifi_secret_clear(auth->secret.snonce, 32);
  return 0;
}

static int generate(void *ctx, uint8_t *out, size_t n) {
  return mbedtls_ctr_drbg_random(ctx, out, n);
}

static bool initialize_random(WifiAuth *auth) {
  if (!auth->random) {
    mbedtls_ctr_drbg_context *rng = os_zalloc(sizeof(*rng));
    if (!rng) {
      return false;
    }
    auth->rng = rng;
    mbedtls_ctr_drbg_init(rng);
    mbedtls_ctr_drbg_set_entropy_len(rng, 32);
    static const uint8_t personal[] = "firmftp upstream supplicant v1";
    if (mbedtls_ctr_drbg_set_nonce_len(rng, 0) ||
        mbedtls_ctr_drbg_seed(
            rng, seed, auth, personal, sizeof(personal) - 1)) {
      return false;
    }
    // A new association obtains a fresh device seed. If this DRBG exhausts
    // its request budget, fail closed and reconnect for a new seed. Leave room
    // for the library counter increment before it requests reseeding.
    mbedtls_ctr_drbg_set_reseed_interval(rng, INT32_MAX - 1);
    auth->random = generate;
    auth->random_ctx = rng;
  }
  return true;
}

static bool start(WifiAuth *auth, const uint8_t mac[6], const uint8_t ap[6]) {
  if ((owner && owner != auth) || !auth->secret.ap_rsn_bytes) {
    return false;
  }
  owner = auth;
  memcpy(auth->mac, mac, 6);
  memcpy(auth->ap, ap, 6);
  if (!initialize_random(auth)) {
    return false;
  }
  ff_wpa_set_random(auth->random, auth->random_ctx);
  struct wpa_sm_ctx *c = os_zalloc(sizeof(*c));
  if (!c) {
    return false;
  }
  c->ctx = auth;
  c->msg_ctx = auth;
  c->set_state = state_set;
  c->get_state = state_get;
  c->deauthenticate = deauthenticate;
  c->reconnect = reconnect;
  c->mlme_setprotection = mlme_protection;
  c->set_key = set_key;
  c->get_network_ctx = network_ctx;
  c->get_bssid = bssid;
  c->ether_send = send_packet;
  c->get_beacon_ie = beacon;
  c->cancel_auth_timeout = cancel_auth_timeout;
  c->alloc_eapol = alloc_eapol;
  struct wpa_sm *sm = wpa_sm_init(c);
  auth->sm = sm;
  if (!sm) {
    os_free(c);
    return false;
  }
  struct rsn_supp_config conf = {0};
  conf.network_ctx = auth;
  bool wpa1 = wifi_security_wpa1(auth->security);
  int cipher =
      wifi_security_tkip(auth->security) ? WPA_CIPHER_TKIP : WPA_CIPHER_CCMP;
  conf.allowed_pairwise_cipher = cipher;
  conf.disable_pmksa_caching = true;
  conf.wpa_deny_ptk0_rekey = 1;
  wpa_sm_set_config(sm, &conf);
  wpa_sm_set_own_addr(sm, mac);
  wpa_sm_set_param(sm, WPA_PARAM_PROTO, wpa1 ? WPA_PROTO_WPA : WPA_PROTO_RSN);
  wpa_sm_set_param(sm, WPA_PARAM_PAIRWISE, cipher);
  wpa_sm_set_param(sm, WPA_PARAM_GROUP, cipher);
  wpa_sm_set_param(sm, WPA_PARAM_KEY_MGMT, WPA_KEY_MGMT_PSK);
  wpa_sm_set_param(sm, WPA_PARAM_RSN_ENABLED, !wpa1);
  wpa_sm_set_param(sm, WPA_PARAM_MFP, 0);
  wpa_sm_set_pmk(sm, auth->secret.pmk, 32, NULL, NULL, 0);
  wifi_secret_clear(auth->secret.pmk, 32);
  uint8_t assoc_ie[24];
  size_t assoc_size = wifi_security_ie(auth->security, assoc_ie);
  if (!assoc_size || wpa_sm_set_assoc_wpa_ie(sm, assoc_ie, assoc_size) ||
      (wpa1 ? wpa_sm_set_ap_wpa_ie(
                  sm, auth->secret.ap_rsn, auth->secret.ap_rsn_bytes)
            : wpa_sm_set_ap_rsn_ie(
                  sm, auth->secret.ap_rsn, auth->secret.ap_rsn_bytes)) ||
      wpa_sm_set_ap_rsnxe(
          sm,
          auth->secret.ap_rsnxe_bytes ? auth->secret.ap_rsnxe : NULL,
          auth->secret.ap_rsnxe_bytes)) {
    return false;
  }
  wpa_sm_notify_assoc(sm, ap);
  auth->state = WPA_ASSOCIATED;
  return true;
}

bool wifi_auth_init(WifiAuth *auth,
                    const uint8_t pmk[32],
                    const uint8_t entropy_seed[32]) {
  if (!auth || !pmk || !entropy_seed || owner) {
    return false;
  }
  memset(auth, 0, sizeof(*auth));
  unsigned nonzero = 0;
  for (unsigned i = 0; i < 32; ++i) {
    nonzero |= entropy_seed[i];
  }
  if (!nonzero) {
    return false;
  }
  memcpy(auth->secret.pmk, pmk, 32);
  memcpy(auth->secret.snonce, entropy_seed, 32);
  auth->result.initialized = true;
  return true;
}

bool wifi_auth_random_source(WifiAuth *auth,
                             int (*fn)(void *, uint8_t *, size_t),
                             void *ctx) {
  if (!auth || !auth->result.initialized || auth->sm || !fn) {
    return false;
  }
  auth->random = fn;
  auth->random_ctx = ctx;
  return true;
}

bool wifi_auth_set_ap(WifiAuth *auth,
                      const uint8_t *rsn,
                      size_t n,
                      const uint8_t *xe,
                      size_t xn) {
  if (!auth || !auth->result.initialized || auth->sm || !rsn || n > 257 ||
      n < 2 || xn > 18 || (!xe && xn)) {
    return false;
  }
  memcpy(auth->secret.ap_rsn, rsn, n);
  auth->secret.ap_rsn_bytes = (uint16_t)n;
  if (xn) {
    memcpy(auth->secret.ap_rsnxe, xe, xn);
  }
  auth->secret.ap_rsnxe_bytes = (uint16_t)xn;
  auth->result.full_handshake = true;
  return true;
}

static void process(WifiAuth *auth, const uint8_t *p, size_t n) {
  ff_wpa_set_random(auth->random, auth->random_ctx);
  if (wpa_sm_rx_eapol(auth->sm, auth->ap, p, n, FRAME_ENCRYPTION_UNKNOWN) <=
      0) {
    ++auth->dropped;
  }
  // No local parsing, key derivation, replay policy or MIC decision.
}

WifiAuthError wifi_auth_receive(WifiAuth *auth,
                                const uint8_t *p,
                                size_t n,
                                const uint8_t mac[6],
                                const uint8_t ap[6]) {
  if (!auth || !p || !mac || !ap || !auth->result.initialized) {
    return WIFI_AUTH_ARGUMENT;
  }
  if (auth->security == WIFI_SECURITY_WEP ||
      auth->security == WIFI_SECURITY_OPEN) {
    return WIFI_AUTH_ARGUMENT;
  }
  if (auth->failed) {
    return auth->result.error;
  }
  if (n > 512) {
    ++auth->dropped;
    return WIFI_AUTH_OK;
  }
  if (!auth->sm && !start(auth, mac, ap)) {
    fail(auth);
    return auth->result.error;
  }
  if (memcmp(mac, auth->mac, 6) || memcmp(ap, auth->ap, 6)) {
    return WIFI_AUTH_ARGUMENT;
  }
  if (auth->action_count) {
    if (auth->rx_count == 4) {
      fail(auth);
      return auth->result.error;
    }
    unsigned i = (auth->rx_head + auth->rx_count++) % 4;
    auth->rx[i].bytes = (uint16_t)n;
    memcpy(auth->rx[i].data, p, n);
  } else {
    process(auth, p, n);
  }
  return auth->result.error;
}

const WifiAuthAction *wifi_auth_action(const WifiAuth *auth) {
  return auth && auth->action_count ? &auth->actions[auth->action_head] : NULL;
}

void wifi_auth_action_done(WifiAuth *auth) {
  if (!auth || !auth->action_count || auth->failed) {
    return;
  }
  WifiAuthAction *action = &auth->actions[auth->action_head];
  if (action->kind == WIFI_ACTION_KEY) {
    if (auth->security == WIFI_SECURITY_WEP) {
      if (auth->action_count == 1) {
        auth->result.key_mask = 3;
        auth->completed = true;
        auth->result.keys_ready = true;
      }
    } else {
      if (auth->result.key_mask == 3) {
        ++auth->result.group_keys_submitted;
      }
      auth->result.key_mask |= action->group ? 2 : 1;
    }
  } else if (action->bytes >= 7) {
    uint16_t flags = WPA_GET_BE16(action->data + 5);
    if (flags & WPA_KEY_INFO_REQUEST) {
      // A MIC failure report is neither a handshake response nor a rekey.
    } else if (!(flags & WPA_KEY_INFO_KEY_TYPE)) {
      ++auth->result.group2_submitted;
    } else if (action->bytes == 99 && !action->data[97] && !action->data[98]) {
      // WPA1 M4 need not set SECURE; unlike M2 it has no association IE.
      ++auth->result.m4_submitted;
    } else {
      ++auth->result.m2_submitted;
    }
  }
  wifi_secret_clear(action, sizeof(*action));
  auth->action_head = (auth->action_head + 1) % 8;
  --auth->action_count;
  if (!auth->action_count && auth->rx_count) {
    unsigned i = auth->rx_head;
    process(auth, auth->rx[i].data, auth->rx[i].bytes);
    wifi_secret_clear(&auth->rx[i], sizeof(auth->rx[i]));
    auth->rx_head = (i + 1) % 4;
    --auth->rx_count;
  }
  auth->result.reply_pending = auth->action_count != 0;
}

bool wifi_auth_ready(const WifiAuth *auth) {
  return auth && auth->result.initialized && auth->completed && !auth->failed &&
         !auth->action_count && !auth->rx_count && auth->result.key_mask == 3;
}

static bool can_dispatch_timer(void *ctx) {
  const WifiAuth *auth = ctx;
  return !auth->failed && !auth->action_count;
}

void wifi_auth_tick(WifiAuth *auth, uint32_t ms) {
  ff_wpa_clock(ms);
  if (auth && auth->sm && !auth->failed && !auth->action_count) {
    ff_wpa_set_random(auth->random, auth->random_ctx);
    ff_wpa_run_timers(can_dispatch_timer, auth);
    if (!auth->failed && !auth->action_count && auth->rx_count) {
      unsigned i = auth->rx_head;
      process(auth, auth->rx[i].data, auth->rx[i].bytes);
      wifi_secret_clear(&auth->rx[i], sizeof(auth->rx[i]));
      auth->rx_head = (i + 1) % 4;
      --auth->rx_count;
    }
  }
}

void wifi_auth_clear(WifiAuth *auth) {
  if (!auth) {
    return;
  }
  if (owner == auth && auth->sm) {
    wpa_sm_deinit(auth->sm);
    auth->sm = NULL;
  }
  if (owner == auth && auth->rng) {
    mbedtls_ctr_drbg_free(auth->rng);
    os_free(auth->rng);
    auth->rng = NULL;
  }
  if (owner == auth) {
    owner = NULL;
    ff_wpa_set_random(NULL, NULL);
    ff_wpa_cancel_timers();
  }
  wifi_secret_clear(&auth->secret, sizeof(auth->secret));
  wifi_secret_clear(auth->actions, sizeof(auth->actions));
  wifi_secret_clear(auth->rx, sizeof(auth->rx));
  memset(auth->mac, 0, 6);
  memset(auth->ap, 0, 6);
  auth->action_count = auth->rx_count = 0;
  auth->random = NULL;
  auth->random_ctx = NULL;
  auth->sm = auth->rng = NULL;
  auth->result.initialized = false;
  auth->result.reply_pending = false;
}

const char *wifi_auth_error_name(WifiAuthError e) {
  static const char *names[] = {"OK",
                                "ARGUMENT",
                                "FORMAT",
                                "STATE",
                                "REPLAY",
                                "NONCE_CHANGED",
                                "RETRY_LIMIT",
                                "CRYPTO",
                                "MIC",
                                "UNWRAP",
                                "KEYDATA",
                                "RSN_MISMATCH",
                                "REKEY_UNSUPPORTED",
                                "GTK_REUSE",
                                "GROUP_LIMIT"};
  return (unsigned)e < sizeof(names) / sizeof(*names) ? names[e] : "UNKNOWN";
}
