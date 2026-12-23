/* SPDX-License-Identifier: GPL-3.0-only */
// Exercise TLS 1.3 key updates in the patched Mbed TLS client through its
// public API, with the updater's own TLS configuration. A real OpenSSL server
// completes every handshake.
//
// In the scripted scenarios this program then plays the server itself. It
// protects records with its own copy of the RFC 8446 key schedule, built from
// HMAC and the AEAD cipher alone, so a mistake in the library's derivation
// cannot cancel out. It also opens whatever the client sends, which shows the
// keys and record numbers the client used.
//
// The exchange scenario keeps the real server for the whole connection.
#include "net_https.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>

enum {
  kAlert = 21,
  kHandshake = 22,
  kApplicationData = 23,
  kKeyUpdate = 24,
  kUpdateNotRequested = 0,
  kUpdateRequested = 1,
  kAlertUnexpectedMessage = 10,
  kAlertIllegalParameter = 47,
  kAlertDecodeError = 50,
  kSecretMax = 48,
  kIvSize = 12,
  kTagSize = 16,
  kRecordHeader = 5,
  kContentMax = 256
};

typedef struct {
  int socket_fd;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config config;
  mbedtls_x509_crt roots;
  // Once set, the test supplies what the client receives and keeps what it
  // sends. Until then both go to the real server.
  bool scripted;
  uint8_t incoming[2048];
  size_t incoming_size, incoming_read;
  uint8_t outgoing[2048];
  size_t outgoing_size, outgoing_read;
  // Bytes the scripted transport still accepts before it reports that it
  // would block.
  size_t send_allowance;
  // The test's own view of the negotiated suite, and of each direction's
  // current traffic secret and next record number.
  psa_algorithm_t hash, cipher;
  psa_key_type_t key_type;
  size_t hash_size, key_size;
  uint8_t client_secret[kSecretMax], server_secret[kSecretMax];
  uint64_t client_sequence, server_sequence;
} Peer;

static unsigned server_port;
static char trusted_roots[16384];
static int64_t utc;

static int transport_send(void *context,
                          const unsigned char *data,
                          size_t size) {
  Peer *peer = context;
  if (!peer->scripted) {
    ssize_t sent = send(peer->socket_fd, data, size, 0);
    return sent > 0 ? (int)sent : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
  }
  if (!peer->send_allowance) {
    return MBEDTLS_ERR_SSL_WANT_WRITE;
  }
  if (size > peer->send_allowance) {
    size = peer->send_allowance;
  }
  assert(size <= sizeof(peer->outgoing) - peer->outgoing_size);
  memcpy(peer->outgoing + peer->outgoing_size, data, size);
  peer->outgoing_size += size;
  peer->send_allowance -= size;
  return (int)size;
}
static int transport_receive(void *context, unsigned char *data, size_t size) {
  Peer *peer = context;
  if (!peer->scripted) {
    ssize_t count = recv(peer->socket_fd, data, size, 0);
    return count >= 0 ? (int)count : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
  }
  size_t available = peer->incoming_size - peer->incoming_read;
  if (!available) {
    return MBEDTLS_ERR_SSL_WANT_READ;
  }
  if (size > available) {
    size = available;
  }
  memcpy(data, peer->incoming + peer->incoming_read, size);
  peer->incoming_read += size;
  return (int)size;
}
// The library reports both application traffic secrets once, as the handshake
// derives them. Later generations are never reported: the test derives those.
static void keep_secret(void *context,
                        mbedtls_ssl_key_export_type type,
                        const unsigned char *secret,
                        size_t size,
                        const unsigned char client_random[32],
                        const unsigned char server_random[32],
                        mbedtls_tls_prf_types prf) {
  Peer *peer = context;
  (void)client_random;
  (void)server_random;
  (void)prf;
  uint8_t *target = NULL;
  if (type == MBEDTLS_SSL_KEY_EXPORT_TLS1_3_CLIENT_APPLICATION_TRAFFIC_SECRET) {
    target = peer->client_secret;
  } else if (type ==
             MBEDTLS_SSL_KEY_EXPORT_TLS1_3_SERVER_APPLICATION_TRAFFIC_SECRET) {
    target = peer->server_secret;
  }
  if (target) {
    assert(size <= kSecretMax);
    memcpy(target, secret, size);
    peer->hash_size = size;
  }
}

// HKDF-Expand-Label(secret, label, "", size) from RFC 8446 section 7.1.
// Every output here fits in one hash, so HKDF-Expand is a single HMAC over
// the label structure and a block counter of one.
static void expand_label(const Peer *peer,
                         const uint8_t *secret,
                         const char *label,
                         uint8_t *output,
                         size_t size) {
  uint8_t info[64];
  size_t label_size = strlen(label);
  size_t info_size = 0;
  assert(size <= peer->hash_size && label_size <= 32);
  info[info_size++] = (uint8_t)(size >> 8);
  info[info_size++] = (uint8_t)size;
  info[info_size++] = (uint8_t)(6 + label_size);
  memcpy(info + info_size, "tls13 ", 6);
  info_size += 6;
  memcpy(info + info_size, label, label_size);
  info_size += label_size;
  info[info_size++] = 0;  // Empty context.
  info[info_size++] = 1;  // HKDF-Expand block counter.
  psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_type(&attributes, PSA_KEY_TYPE_HMAC);
  psa_set_key_algorithm(&attributes, PSA_ALG_HMAC(peer->hash));
  psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE);
  psa_key_id_t key;
  psa_status_t status =
      psa_import_key(&attributes, secret, peer->hash_size, &key);
  assert(status == PSA_SUCCESS);
  uint8_t block[kSecretMax];
  size_t block_size = 0;
  status = psa_mac_compute(key,
                           PSA_ALG_HMAC(peer->hash),
                           info,
                           info_size,
                           block,
                           sizeof(block),
                           &block_size);
  assert(status == PSA_SUCCESS && block_size == peer->hash_size);
  status = psa_destroy_key(key);
  assert(status == PSA_SUCCESS);
  memcpy(output, block, size);
}
// application_traffic_secret_N+1, RFC 8446 section 7.2.
static void next_generation(const Peer *peer, uint8_t *secret) {
  uint8_t next[kSecretMax];
  expand_label(peer, secret, "traffic upd", next, peer->hash_size);
  memcpy(secret, next, peer->hash_size);
}
static psa_key_id_t traffic_key(const Peer *peer,
                                const uint8_t *secret,
                                psa_key_usage_t usage,
                                uint8_t iv[kIvSize]) {
  uint8_t key_bytes[32];
  expand_label(peer, secret, "key", key_bytes, peer->key_size);
  expand_label(peer, secret, "iv", iv, kIvSize);
  psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_type(&attributes, peer->key_type);
  psa_set_key_algorithm(&attributes, peer->cipher);
  psa_set_key_usage_flags(&attributes, usage);
  psa_key_id_t key;
  psa_status_t status =
      psa_import_key(&attributes, key_bytes, peer->key_size, &key);
  assert(status == PSA_SUCCESS);
  return key;
}
// The per-record nonce: the record number, big-endian, XORed into the IV.
static void record_nonce(uint8_t nonce[kIvSize],
                         const uint8_t iv[kIvSize],
                         uint64_t sequence) {
  memcpy(nonce, iv, kIvSize);
  for (unsigned index = 0; index < 8; ++index) {
    nonce[kIvSize - 1 - index] ^= (uint8_t)(sequence >> (8 * index));
  }
}

// Protect one record as a server holding `secret` would, and queue it for
// the client to receive.
static void server_sends_under(Peer *peer,
                               const uint8_t *secret,
                               uint64_t sequence,
                               uint8_t type,
                               const void *content,
                               size_t size) {
  if (peer->incoming_read == peer->incoming_size) {
    peer->incoming_read = peer->incoming_size = 0;
  }
  uint8_t plaintext[kContentMax + 1];
  assert(size <= kContentMax);
  memcpy(plaintext, content, size);
  plaintext[size] = type;
  size_t sealed_size = size + 1 + kTagSize;
  assert(kRecordHeader + sealed_size <=
         sizeof(peer->incoming) - peer->incoming_size);
  uint8_t *record = peer->incoming + peer->incoming_size;
  record[0] = kApplicationData;
  record[1] = 3;
  record[2] = 3;
  record[3] = (uint8_t)(sealed_size >> 8);
  record[4] = (uint8_t)sealed_size;
  uint8_t iv[kIvSize], nonce[kIvSize];
  psa_key_id_t key = traffic_key(peer, secret, PSA_KEY_USAGE_ENCRYPT, iv);
  record_nonce(nonce, iv, sequence);
  size_t written = 0;
  psa_status_t status = psa_aead_encrypt(key,
                                         peer->cipher,
                                         nonce,
                                         kIvSize,
                                         record,
                                         kRecordHeader,
                                         plaintext,
                                         size + 1,
                                         record + kRecordHeader,
                                         sealed_size,
                                         &written);
  assert(status == PSA_SUCCESS && written == sealed_size);
  status = psa_destroy_key(key);
  assert(status == PSA_SUCCESS);
  peer->incoming_size += kRecordHeader + sealed_size;
}
static void server_sends(Peer *peer,
                         uint8_t type,
                         const void *content,
                         size_t size) {
  server_sends_under(
      peer, peer->server_secret, peer->server_sequence++, type, content, size);
}
static void server_says(Peer *peer, const char *text) {
  server_sends(peer, kApplicationData, text, strlen(text));
}
// A KeyUpdate under the current keys; everything after it uses the next ones.
static void server_updates_keys(Peer *peer, uint8_t request) {
  const uint8_t message[] = {kKeyUpdate, 0, 0, 1, request};
  server_sends(peer, kHandshake, message, sizeof(message));
  next_generation(peer, peer->server_secret);
  peer->server_sequence = 0;
}

// Take the next record the client sent and open it with the keys and record
// number the test expects the client to be using; anything else fails here.
// Returns false once the client has sent nothing more.
static bool client_sent(Peer *peer,
                        uint8_t *type,
                        uint8_t *content,
                        size_t *size) {
  size_t available = peer->outgoing_size - peer->outgoing_read;
  if (!available) {
    return false;
  }
  const uint8_t *record = peer->outgoing + peer->outgoing_read;
  assert(available >= kRecordHeader && record[0] == kApplicationData &&
         record[1] == 3 && record[2] == 3);
  size_t sealed_size = (size_t)record[3] << 8 | record[4];
  assert(sealed_size > kTagSize && sealed_size <= kContentMax &&
         available >= kRecordHeader + sealed_size);
  uint8_t iv[kIvSize], nonce[kIvSize], plaintext[kContentMax];
  psa_key_id_t key =
      traffic_key(peer, peer->client_secret, PSA_KEY_USAGE_DECRYPT, iv);
  record_nonce(nonce, iv, peer->client_sequence++);
  size_t opened = 0;
  psa_status_t status = psa_aead_decrypt(key,
                                         peer->cipher,
                                         nonce,
                                         kIvSize,
                                         record,
                                         kRecordHeader,
                                         record + kRecordHeader,
                                         sealed_size,
                                         plaintext,
                                         sizeof(plaintext),
                                         &opened);
  assert(status == PSA_SUCCESS);
  status = psa_destroy_key(key);
  assert(status == PSA_SUCCESS);
  // The content type is the last nonzero byte; zero padding may follow it.
  while (opened && !plaintext[opened - 1]) {
    --opened;
  }
  assert(opened);
  *type = plaintext[--opened];
  memcpy(content, plaintext, opened);
  *size = opened;
  peer->outgoing_read += kRecordHeader + sealed_size;
  return true;
}
static void expect_client_said(Peer *peer, const char *text) {
  uint8_t type, content[kContentMax];
  size_t size;
  bool sent = client_sent(peer, &type, content, &size);
  assert(sent && type == kApplicationData && size == strlen(text) &&
         !memcmp(content, text, size));
}
// The client's own KeyUpdate, never asking for one back. Its later records
// use its next keys.
static void expect_client_updated_keys(Peer *peer) {
  const uint8_t message[] = {kKeyUpdate, 0, 0, 1, kUpdateNotRequested};
  uint8_t type, content[kContentMax];
  size_t size;
  bool sent = client_sent(peer, &type, content, &size);
  assert(sent && type == kHandshake && size == sizeof(message) &&
         !memcmp(content, message, size));
  next_generation(peer, peer->client_secret);
  peer->client_sequence = 0;
}
static void expect_client_alert(Peer *peer, uint8_t description) {
  uint8_t type, content[kContentMax];
  size_t size;
  bool sent = client_sent(peer, &type, content, &size);
  assert(sent && type == kAlert && size == 2 && content[0] == 2 &&
         content[1] == description);
}
static void expect_client_silent(const Peer *peer) {
  assert(peer->outgoing_read == peer->outgoing_size);
}
static void expect_read(Peer *peer, const char *text) {
  uint8_t buffer[64];
  size_t size = strlen(text);
  size_t have = 0;
  assert(size <= sizeof(buffer));
  while (have < size) {
    int count = mbedtls_ssl_read(&peer->ssl, buffer + have, size - have);
    if (count <= 0) {
      fprintf(stderr, "Read failed: -0x%04x\n", (unsigned)-count);
    }
    assert(count > 0);
    have += (size_t)count;
  }
  assert(!memcmp(buffer, text, size));
}
static void expect_read_fails(Peer *peer, int reason) {
  uint8_t byte;
  int result = mbedtls_ssl_read(&peer->ssl, &byte, 1);
  if (result != reason) {
    fprintf(stderr,
            "Read gave -0x%04x, expected -0x%04x\n",
            (unsigned)-result,
            (unsigned)-reason);
  }
  assert(result == reason);
}
static void expect_write(Peer *peer, const char *text) {
  int result =
      mbedtls_ssl_write(&peer->ssl, (const unsigned char *)text, strlen(text));
  if (result != (int)strlen(text)) {
    fprintf(stderr, "Write gave %d\n", result);
  }
  assert(result == (int)strlen(text));
}
static void expect_write_blocks(Peer *peer, const char *text) {
  int result =
      mbedtls_ssl_write(&peer->ssl, (const unsigned char *)text, strlen(text));
  assert(result == MBEDTLS_ERR_SSL_WANT_WRITE);
}

static uint32_t milliseconds(void) {
  struct timespec now;
  int failed = clock_gettime(CLOCK_MONOTONIC, &now);
  assert(!failed);
  return (uint32_t)(now.tv_sec * 1000u + now.tv_nsec / 1000000);
}
// Connect to the real server and complete a verified TLS 1.3 handshake with
// the updater's limits. A stalled server fails the test instead of hanging it.
static void open_peer(Peer *peer, bool scripted_afterwards) {
  memset(peer, 0, sizeof(*peer));
  peer->send_allowance = SIZE_MAX;
  peer->socket_fd = socket(AF_INET, SOCK_STREAM, 0);
  assert(peer->socket_fd >= 0);
  struct timeval limit = {10, 0};
  int failed = setsockopt(
      peer->socket_fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
  assert(!failed);
  failed = setsockopt(
      peer->socket_fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
  assert(!failed);
  struct sockaddr_in remote = {0};
  remote.sin_family = AF_INET;
  remote.sin_port = htons((uint16_t)server_port);
  remote.sin_addr.s_addr = htonl(0x7f000001u);
  failed = connect(peer->socket_fd, (struct sockaddr *)&remote, sizeof(remote));
  assert(!failed);

  update_tls_set_time(utc);
  update_tls_set_milliseconds(milliseconds());
  mbedtls_ssl_init(&peer->ssl);
  mbedtls_ssl_config_init(&peer->config);
  mbedtls_x509_crt_init(&peer->roots);
  int result = mbedtls_x509_crt_parse(&peer->roots,
                                      (const unsigned char *)trusted_roots,
                                      strlen(trusted_roots) + 1);
  assert(!result);
  result = mbedtls_ssl_config_defaults(&peer->config,
                                       MBEDTLS_SSL_IS_CLIENT,
                                       MBEDTLS_SSL_TRANSPORT_STREAM,
                                       MBEDTLS_SSL_PRESET_DEFAULT);
  assert(!result);
  mbedtls_ssl_conf_authmode(&peer->config, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ca_chain(&peer->config, &peer->roots, NULL);
  mbedtls_ssl_conf_min_tls_version(&peer->config, MBEDTLS_SSL_VERSION_TLS1_2);
  mbedtls_ssl_conf_max_tls_version(&peer->config, MBEDTLS_SSL_VERSION_TLS1_3);
  result = mbedtls_ssl_setup(&peer->ssl, &peer->config);
  assert(!result);
  result = mbedtls_ssl_set_hostname(&peer->ssl, "github.com");
  assert(!result);
  mbedtls_ssl_set_bio(
      &peer->ssl, peer, transport_send, transport_receive, NULL);
  mbedtls_ssl_set_export_keys_cb(&peer->ssl, keep_secret, peer);
  result = mbedtls_ssl_handshake(&peer->ssl);
  if (result) {
    fprintf(stderr, "Handshake failed: -0x%04x\n", (unsigned)-result);
  }
  assert(!result);
  assert(mbedtls_ssl_get_version_number(&peer->ssl) ==
         MBEDTLS_SSL_VERSION_TLS1_3);

  switch (mbedtls_ssl_get_ciphersuite_id_from_ssl(&peer->ssl)) {
    case MBEDTLS_TLS1_3_AES_128_GCM_SHA256:
      peer->hash = PSA_ALG_SHA_256;
      peer->cipher = PSA_ALG_GCM;
      peer->key_type = PSA_KEY_TYPE_AES;
      peer->key_size = 16;
      break;
    case MBEDTLS_TLS1_3_AES_256_GCM_SHA384:
      peer->hash = PSA_ALG_SHA_384;
      peer->cipher = PSA_ALG_GCM;
      peer->key_type = PSA_KEY_TYPE_AES;
      peer->key_size = 32;
      break;
    case MBEDTLS_TLS1_3_CHACHA20_POLY1305_SHA256:
      peer->hash = PSA_ALG_SHA_256;
      peer->cipher = PSA_ALG_CHACHA20_POLY1305;
      peer->key_type = PSA_KEY_TYPE_CHACHA20;
      peer->key_size = 32;
      break;
    default:
      assert(!"Unexpected cipher suite");
  }
  assert(peer->hash_size == PSA_HASH_LENGTH(peer->hash));
  peer->scripted = scripted_afterwards;
}
static void close_peer(Peer *peer) {
  mbedtls_ssl_free(&peer->ssl);
  mbedtls_ssl_config_free(&peer->config);
  mbedtls_x509_crt_free(&peer->roots);
  close(peer->socket_fd);
}

// The server changes its keys between two pieces of data. The client reads
// straight through, and owes nothing because nothing was asked of it.
static void update_not_requested(Peer *peer) {
  server_says(peer, "one");
  server_updates_keys(peer, kUpdateNotRequested);
  server_says(peer, "two");
  expect_read(peer, "one");
  expect_read(peer, "two");
  expect_client_silent(peer);
  expect_write(peer, "ping");
  expect_client_said(peer, "ping");
  expect_client_silent(peer);
}
// Asked to update, the client stays quiet while it has nothing to send, then
// puts its own KeyUpdate ahead of its next data and sends that data under its
// next keys. One reply is enough.
static void update_requested(Peer *peer) {
  server_says(peer, "one");
  server_updates_keys(peer, kUpdateRequested);
  server_says(peer, "two");
  expect_read(peer, "one");
  expect_read(peer, "two");
  expect_client_silent(peer);
  expect_write(peer, "ping");
  expect_client_updated_keys(peer);
  expect_client_said(peer, "ping");
  expect_write(peer, "pong");
  expect_client_said(peer, "pong");
  expect_client_silent(peer);
}
// Three updates before any data: the client must be three generations on.
// Two of them asked for a reply while the client was silent; it owes one.
static void updates_in_a_row(Peer *peer) {
  server_updates_keys(peer, kUpdateRequested);
  server_updates_keys(peer, kUpdateRequested);
  server_updates_keys(peer, kUpdateNotRequested);
  server_says(peer, "three");
  expect_read(peer, "three");
  expect_write(peer, "ping");
  expect_client_updated_keys(peer);
  expect_client_said(peer, "ping");
  expect_client_silent(peer);
}
// After an update the previous keys are gone: a record that they would have
// produced next no longer verifies.
static void old_keys_refused(Peer *peer) {
  uint8_t previous[kSecretMax];
  memcpy(previous, peer->server_secret, sizeof(previous));
  uint64_t following = peer->server_sequence + 1;
  server_updates_keys(peer, kUpdateNotRequested);
  server_sends_under(peer, previous, following, kApplicationData, "old", 3);
  expect_read_fails(peer, MBEDTLS_ERR_SSL_INVALID_MAC);
}
static void bad_request_value(Peer *peer) {
  const uint8_t message[] = {kKeyUpdate, 0, 0, 1, 2};
  server_sends(peer, kHandshake, message, sizeof(message));
  expect_read_fails(peer, MBEDTLS_ERR_SSL_ILLEGAL_PARAMETER);
  expect_client_alert(peer, kAlertIllegalParameter);
}
static void message_too_long(Peer *peer) {
  const uint8_t message[] = {kKeyUpdate, 0, 0, 2, kUpdateNotRequested, 0};
  server_sends(peer, kHandshake, message, sizeof(message));
  expect_read_fails(peer, MBEDTLS_ERR_SSL_DECODE_ERROR);
  expect_client_alert(peer, kAlertDecodeError);
}
static void message_empty(Peer *peer) {
  const uint8_t message[] = {kKeyUpdate, 0, 0, 0};
  server_sends(peer, kHandshake, message, sizeof(message));
  expect_read_fails(peer, MBEDTLS_ERR_SSL_DECODE_ERROR);
  expect_client_alert(peer, kAlertDecodeError);
}
// Whatever follows a KeyUpdate is under new keys, so it may not share the
// KeyUpdate's record. The keys must not have moved when this is refused: the
// alert still opens with the client's first keys.
static void not_at_record_end(Peer *peer) {
  const uint8_t messages[] = {kKeyUpdate,
                              0,
                              0,
                              1,
                              kUpdateNotRequested,
                              kKeyUpdate,
                              0,
                              0,
                              1,
                              kUpdateNotRequested};
  server_sends(peer, kHandshake, messages, sizeof(messages));
  expect_read_fails(peer, MBEDTLS_ERR_SSL_UNEXPECTED_MESSAGE);
  expect_client_alert(peer, kAlertUnexpectedMessage);
}
// A KeyUpdate may arrive in pieces as long as it ends its last record.
static void split_across_records(Peer *peer) {
  const uint8_t message[] = {kKeyUpdate, 0, 0, 1, kUpdateNotRequested};
  server_sends(peer, kHandshake, message, 4);
  server_sends(peer, kHandshake, message + 4, 1);
  next_generation(peer, peer->server_secret);
  peer->server_sequence = 0;
  server_says(peer, "two");
  expect_read(peer, "two");
}
// The transport stalls partway through the client's KeyUpdate. The write is
// retried, as the library requires, and the data must then go out exactly
// once, after the whole KeyUpdate and under the next keys. A second request
// that arrives while the first reply is still leaving needs no reply of its
// own.
static void reply_through_stalled_transport(Peer *peer) {
  server_updates_keys(peer, kUpdateRequested);
  server_says(peer, "one");
  expect_read(peer, "one");
  peer->send_allowance = 3;
  expect_write_blocks(peer, "ping");
  server_updates_keys(peer, kUpdateRequested);
  server_says(peer, "two");
  expect_read(peer, "two");
  expect_write_blocks(peer, "ping");
  peer->send_allowance = SIZE_MAX;
  expect_write(peer, "ping");
  expect_client_updated_keys(peer);
  expect_client_said(peer, "ping");
  expect_write(peer, "pong");
  expect_client_said(peer, "pong");
  expect_client_silent(peer);
}
// The request arrives while a record of the client's own is still leaving.
// That record was protected before the request, so it completes unchanged
// and exactly once; the KeyUpdate goes ahead of the next new record.
static void request_during_stalled_write(Peer *peer) {
  peer->send_allowance = 3;
  expect_write_blocks(peer, "ping");
  server_updates_keys(peer, kUpdateRequested);
  server_says(peer, "one");
  expect_read(peer, "one");
  peer->send_allowance = SIZE_MAX;
  expect_write(peer, "ping");
  expect_client_said(peer, "ping");
  expect_client_silent(peer);
  expect_write(peer, "pong");
  expect_client_updated_keys(peer);
  expect_client_said(peer, "pong");
  expect_client_silent(peer);
}

typedef struct {
  const char *name;
  void (*run)(Peer *peer);
} Scenario;
static const Scenario scenarios[] = {
    {"update_not_requested", update_not_requested},
    {"update_requested", update_requested},
    {"updates_in_a_row", updates_in_a_row},
    {"old_keys_refused", old_keys_refused},
    {"bad_request_value", bad_request_value},
    {"message_too_long", message_too_long},
    {"message_empty", message_empty},
    {"not_at_record_end", not_at_record_end},
    {"split_across_records", split_across_records},
    {"reply_through_stalled_transport", reply_through_stalled_transport},
    {"request_during_stalled_write", request_during_stalled_write},
};

// Both directions against the real server. The test driver makes the server
// request an update before it answers; the server then accepts the second
// line only if the client's KeyUpdate and its next keys are right.
static void exchange_with_server(void) {
  Peer peer;
  open_peer(&peer, false);
  expect_write(&peer, "ping-1\n");
  expect_read(&peer, "pong\n");
  expect_write(&peer, "ping-2\n");
  // Stay connected until the server has read that line and closes.
  uint8_t byte;
  int result = mbedtls_ssl_read(&peer.ssl, &byte, 1);
  assert(result <= 0 && result != MBEDTLS_ERR_SSL_WANT_READ);
  close_peer(&peer);
  puts("PASS exchange");
}

int main(int argc, char **argv) {
  assert(argc == 5);
  server_port = (unsigned)strtoul(argv[1], NULL, 10);
  FILE *file = fopen(argv[2], "rb");
  assert(file);
  size_t bytes = fread(trusted_roots, 1, sizeof(trusted_roots) - 1, file);
  assert(!ferror(file) && feof(file));
  fclose(file);
  trusted_roots[bytes] = 0;
  utc = strtoll(argv[3], NULL, 10);
  psa_status_t status = psa_crypto_init();
  assert(status == PSA_SUCCESS);
  if (!strcmp(argv[4], "exchange")) {
    exchange_with_server();
    return 0;
  }
  assert(!strcmp(argv[4], "scripted"));
  // One fresh connection per scenario; the server accepts that many.
  for (size_t index = 0; index < sizeof(scenarios) / sizeof(scenarios[0]);
       ++index) {
    Peer peer;
    open_peer(&peer, true);
    scenarios[index].run(&peer);
    close_peer(&peer);
    printf("PASS %s\n", scenarios[index].name);
    fflush(stdout);
  }
  return 0;
}
