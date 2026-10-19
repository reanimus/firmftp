/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WIFI_AUTH_PACKET_MAX 512u
#define WIFI_AUTH_REPLY_SIZE 121u
/* Single ARM11 application-context adapter. Upstream state uses a bounded
 * private arena; callbacks queue copied packets/key commands. RX is deferred
 * while those actions are pending. A completed upstream state becomes usable
 * only after all key/TX operations succeed. Public results contain no secrets.
 * Legacy result fields remain for historical diagnostic ABI; new logs report
 * only counters populated by the upstream adapter. */
typedef enum {
    WIFI_AUTH_OK, WIFI_AUTH_ARGUMENT, WIFI_AUTH_FORMAT, WIFI_AUTH_STATE,
    WIFI_AUTH_REPLAY, WIFI_AUTH_NONCE_CHANGED, WIFI_AUTH_RETRY_LIMIT,
    WIFI_AUTH_CRYPTO, WIFI_AUTH_MIC, WIFI_AUTH_UNWRAP, WIFI_AUTH_KEYDATA,
    WIFI_AUTH_RSN_MISMATCH, WIFI_AUTH_REKEY_UNSUPPORTED, WIFI_AUTH_GTK_REUSE,
    WIFI_AUTH_GROUP_LIMIT
} WifiAuthError;
typedef struct {
    uint32_t m1_received, m2_submitted, m3_received, mic_failures, replay_rejected;
    uint16_t m3_bytes, encrypted_key_bytes;
    bool initialized, m1_seen, reply_pending, m3_verified;
    WifiAuthError error;
    uint32_t m4_submitted;
    uint16_t reply_bytes, keydata_bytes;
    uint8_t key_mask, gtk_index, keydata_last_ie;
    bool full_handshake, keys_ready;
    uint32_t group_received,group_mic_verified,group2_submitted,group_keys_submitted,group_duplicates;
    uint16_t group_bytes,group_encrypted_bytes;
    uint8_t group_index,gtk_history_count;
    bool group_key_pending,group_reply;
} WifiAuthResult;
typedef enum { WIFI_ACTION_TX, WIFI_ACTION_KEY } WifiActionKind;
typedef struct { WifiActionKind kind; uint16_t bytes; bool group; uint8_t data[512]; } WifiAuthAction;
typedef struct {
    WifiAuthResult result;
    struct {
        uint8_t pmk[32],snonce[32],ap_rsn[257],ap_rsnxe[18];
        uint16_t ap_rsn_bytes,ap_rsnxe_bytes;
    } secret;
    void *sm,*rng;
    int state,mode;
    bool completed,failed,seed_used;
    uint8_t mac[6],ap[6];
    WifiAuthAction actions[8];unsigned action_head,action_count;
    struct {uint16_t bytes;uint8_t data[512];} rx[4];
    unsigned rx_head,rx_count;
    uint32_t dropped,queued_keys,queued_tx;
    int (*random)(void *,uint8_t *,size_t);void *random_ctx;
} WifiAuth;
/* Optional platform RNG override; must produce cryptographic bytes or return -1.
 * Default seeds a private CTR_DRBG with the device-generated 32-byte seed passed
 * to init. Set only before the first received frame; host adapters use this same
 * interface for independent public test vectors, never linked into target. */
bool wifi_auth_random_source(WifiAuth *,int (*)(void *,uint8_t *,size_t),void *);
const WifiAuthAction *wifi_auth_action(const WifiAuth *);
void wifi_auth_action_done(WifiAuth *);
bool wifi_auth_ready(const WifiAuth *);
void wifi_auth_tick(WifiAuth *,uint32_t);

extern const uint8_t wifi_rsn_ie[22];
void wifi_secret_clear(void *,size_t);
bool wifi_equal(const void *,const void *,size_t);
bool wifi_hmac_sha1(const uint8_t *,size_t,const uint8_t *,size_t,uint8_t out[20]);
bool wifi_ptk(const uint8_t pmk[32],const uint8_t mac[6],const uint8_t ap[6],
            const uint8_t snonce[32],const uint8_t anonce[32],uint8_t out[48]);
bool wifi_aes_unwrap(const uint8_t kek[16],const uint8_t *,size_t,uint8_t *,size_t);
bool wifi_auth_init(WifiAuth *,const uint8_t pmk[32],const uint8_t nonce[32]);
bool wifi_auth_set_ap(WifiAuth *,const uint8_t *rsn,size_t,const uint8_t *rsnxe,size_t);
WifiAuthError wifi_auth_receive(WifiAuth *,const uint8_t *,size_t,const uint8_t mac[6],const uint8_t ap[6]);

void wifi_auth_clear(WifiAuth *);
const char *wifi_auth_error_name(WifiAuthError);
