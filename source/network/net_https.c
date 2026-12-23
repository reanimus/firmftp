/* SPDX-License-Identifier: GPL-3.0-only */
#include "net_https.h"
#include "update_http.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "lwip/tcp.h"
#include "lwip/dns.h"
#include "lwip/netif.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

extern const char *update_ca_data(size_t *size);
#define HTTPS_RX_SIZE 32768u

typedef struct {
  struct tcp_pcb *tcp;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config config;
  mbedtls_x509_crt roots;
  UpdateHttp response;
  char host[64], path[UPDATE_URL_MAX], request[UPDATE_URL_MAX + 256];
  uint8_t received[HTTPS_RX_SIZE];
  // Poll calls TLS on the application's guarded 64 KiB stack, beneath the
  // network poll chain. Keep both HTTP scratch buffers in this transaction's
  // heap owner, including during the handshake.
  uint8_t plaintext[2048];
  char redirect_url[UPDATE_URL_MAX];
  size_t read_at, received_size, request_size, request_sent;
  unsigned phase, redirects;
  uint32_t started, progressed;
  bool connected, closed, socket_error;
} Https;
static Https *client;
static HttpsState state;
static const char *error;
static uintptr_t generation;
static size_t completed_size;
static char negotiated[72];

// Offered in this order; the server makes the final choice. Every suite is
// ephemeral (EC)DHE with an AEAD cipher. ChaCha20-Poly1305 leads because this
// CPU has no AES instructions: AES here is table-driven, so its timing varies
// with the key and data, while ChaCha20 is only additions, rotations and XOR.
// The first three are TLS 1.3, the rest TLS 1.2 for servers without it.
static const int cipher_suites[] = {
    MBEDTLS_TLS1_3_CHACHA20_POLY1305_SHA256,
    MBEDTLS_TLS1_3_AES_128_GCM_SHA256,
    MBEDTLS_TLS1_3_AES_256_GCM_SHA384,
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,
    MBEDTLS_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
    MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
    MBEDTLS_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
    0};
// Key-exchange groups, most preferred first. TLS 1.3 sends a key share for
// the first one and repeats the hello if the server insists on another.
static const uint16_t key_groups[] = {MBEDTLS_SSL_IANA_TLS_GROUP_X25519,
                                      MBEDTLS_SSL_IANA_TLS_GROUP_SECP256R1,
                                      MBEDTLS_SSL_IANA_TLS_GROUP_SECP384R1,
                                      MBEDTLS_SSL_IANA_TLS_GROUP_NONE};
static void socket_close(void) {
  if (client->tcp) {
    tcp_arg(client->tcp, NULL);
    tcp_recv(client->tcp, NULL);
    tcp_err(client->tcp, NULL);
    tcp_abort(client->tcp);
    client->tcp = NULL;
  }
}
static void destroy(void) {
  ++generation;  // Retire DNS replies before releasing their transaction.
  if (!client) {
    return;
  }
  socket_close();
  mbedtls_ssl_free(&client->ssl);
  mbedtls_ssl_config_free(&client->config);
  mbedtls_x509_crt_free(&client->roots);
  free(client);
  client = NULL;
}
void net_https_cancel(void) {
  destroy();
  state = HTTPS_IDLE;
  completed_size = 0;
  error = "Update cancelled";
}
static void fail(const char *message) {
  error = message;
  state = HTTPS_FAILED;
  destroy();
}
static void socket_error(void *argument, err_t err) {
  (void)err;
  Https *connection = argument;
  if (connection) {
    connection->tcp = NULL;
    connection->socket_error = true;
  }
}
static err_t receive(void *argument,
                     struct tcp_pcb *tcp,
                     struct pbuf *packet,
                     err_t err) {
  (void)tcp;
  Https *connection = argument;
  if (!connection || err != ERR_OK) {
    return err;
  }
  if (!packet) {
    connection->closed = true;
    return ERR_OK;
  }
  if (packet->tot_len > HTTPS_RX_SIZE - connection->received_size) {
    return ERR_MEM;
  }
  size_t tail =
      (connection->read_at + connection->received_size) % HTTPS_RX_SIZE;
  size_t first = packet->tot_len;
  if (first > HTTPS_RX_SIZE - tail) {
    first = HTTPS_RX_SIZE - tail;
  }
  pbuf_copy_partial(packet, connection->received + tail, first, 0);
  pbuf_copy_partial(
      packet, connection->received, packet->tot_len - first, first);
  connection->received_size += packet->tot_len;
  pbuf_free(packet);
  return ERR_OK;  // Advertise consumption only when TLS consumes these bytes.
}
static err_t connected(void *argument, struct tcp_pcb *tcp, err_t err) {
  (void)tcp;
  Https *connection = argument;
  if (connection) {
    connection->connected = err == ERR_OK;
    connection->socket_error = err != ERR_OK;
  }
  return ERR_OK;
}
static void resolved(const char *name,
                     const ip_addr_t *address,
                     void *argument) {
  (void)name;
  if ((uintptr_t)argument != generation || !client || state != HTTPS_RUNNING) {
    return;
  }
  if (!address || !IP_IS_V4(address) || !ip4_addr1(ip_2_ip4(address)) ||
      ip4_addr1(ip_2_ip4(address)) == 127 ||
      ip4_addr1(ip_2_ip4(address)) >= 224 || !netif_default ||
      ip4_addr_isbroadcast(ip_2_ip4(address), netif_default)) {
    client->socket_error = true;
    return;
  }
  client->tcp = tcp_new_ip_type(IPADDR_TYPE_V4);
  if (!client->tcp) {
    client->socket_error = true;
    return;
  }
  tcp_arg(client->tcp, client);
  tcp_recv(client->tcp, receive);
  tcp_err(client->tcp, socket_error);
  if (tcp_connect(client->tcp, address, 443, connected) != ERR_OK) {
    client->socket_error = true;
  }
}
static int tls_send(void *argument, const unsigned char *data, size_t length) {
  Https *connection = argument;
  if (!connection->tcp || connection->socket_error || connection->closed) {
    return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
  }
  size_t available = tcp_sndbuf(connection->tcp);
  if (!available) {
    return MBEDTLS_ERR_SSL_WANT_WRITE;
  }
  if (length > available) {
    length = available;
  }
  if (length > 4096) {
    length = 4096;
  }
  err_t err = tcp_write(connection->tcp, data, length, TCP_WRITE_FLAG_COPY);
  if (err == ERR_MEM) {
    return MBEDTLS_ERR_SSL_WANT_WRITE;
  }
  if (err != ERR_OK) {
    return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
  }
  tcp_output(connection->tcp);
  return length;
}
static int tls_receive(void *argument, unsigned char *data, size_t length) {
  Https *connection = argument;
  if (!connection->received_size) {
    return connection->closed         ? 0
           : connection->socket_error ? MBEDTLS_ERR_SSL_INTERNAL_ERROR
                                      : MBEDTLS_ERR_SSL_WANT_READ;
  }
  if (length > connection->received_size) {
    length = connection->received_size;
  }
  size_t first = length;
  if (first > HTTPS_RX_SIZE - connection->read_at) {
    first = HTTPS_RX_SIZE - connection->read_at;
  }
  memcpy(data, connection->received + connection->read_at, first);
  memcpy(data + first, connection->received, length - first);
  connection->read_at = (connection->read_at + length) % HTTPS_RX_SIZE;
  connection->received_size -= length;
  if (connection->tcp) {
    tcp_recved(connection->tcp, length);
  }
  return length;
}
static bool start_request(const char *url, uint32_t now) {
  if (!update_https_url(url, client->host, client->path)) {
    return false;
  }
  if (mbedtls_ssl_session_reset(&client->ssl) ||
      mbedtls_ssl_set_hostname(&client->ssl, client->host)) {
    return false;
  }
  client->request_size = snprintf(
      client->request,
      sizeof(client->request),
      "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: firmftp-updater\r\nAccept: "
      "application/octet-stream\r\nAccept-Encoding: identity\r\nConnection: "
      "close\r\n\r\n",
      client->path,
      client->host);
  if (client->request_size >= sizeof(client->request)) {
    return false;
  }
  client->request_sent = client->read_at = client->received_size = 0;
  client->connected = client->closed = client->socket_error = false;
  client->phase = 0;
  negotiated[0] = 0;
  client->progressed = now;
  ++generation;
  ip_addr_t address;
  err_t err =
      dns_gethostbyname(client->host, &address, resolved, (void *)generation);
  if (err == ERR_OK) {
    resolved(client->host, &address, (void *)generation);
  } else if (err != ERR_INPROGRESS) {
    return false;
  }
  return !client->socket_error;
}
bool net_https_start(
    const char *url, void *output, size_t capacity, uint32_t now, int64_t utc) {
  if (state == HTTPS_RUNNING || !output || !capacity ||
      utc < update_clock_floor() || utc >= 4102444800LL) {
    return false;
  }
  net_https_cancel();
  client = calloc(1, sizeof(*client));
  if (!client) {
    state = HTTPS_FAILED;
    error = "Not enough memory for HTTPS";
    return false;
  }
  update_tls_set_time(utc);
  update_tls_set_milliseconds(now);
  mbedtls_ssl_init(&client->ssl);
  mbedtls_ssl_config_init(&client->config);
  mbedtls_x509_crt_init(&client->roots);
  state = HTTPS_RUNNING;
  client->started = now;
  update_http_init(&client->response, output, capacity);
  size_t update_ca_size;
  const char *update_ca_pem = update_ca_data(&update_ca_size);
  if (psa_crypto_init() != PSA_SUCCESS ||
      mbedtls_x509_crt_parse(&client->roots,
                             (const unsigned char *)update_ca_pem,
                             update_ca_size) != 0 ||
      mbedtls_ssl_config_defaults(&client->config,
                                  MBEDTLS_SSL_IS_CLIENT,
                                  MBEDTLS_SSL_TRANSPORT_STREAM,
                                  MBEDTLS_SSL_PRESET_DEFAULT)) {
    fail("HTTPS initialization failed");
    return false;
  }
  mbedtls_ssl_conf_authmode(&client->config, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ca_chain(&client->config, &client->roots, NULL);
  mbedtls_ssl_conf_min_tls_version(&client->config, MBEDTLS_SSL_VERSION_TLS1_2);
  mbedtls_ssl_conf_max_tls_version(&client->config, MBEDTLS_SSL_VERSION_TLS1_3);
  mbedtls_ssl_conf_ciphersuites(&client->config, cipher_suites);
  mbedtls_ssl_conf_groups(&client->config, key_groups);
  if (mbedtls_ssl_setup(&client->ssl, &client->config)) {
    fail("HTTPS setup failed");
    return false;
  }
  mbedtls_ssl_set_bio(&client->ssl, client, tls_send, tls_receive, NULL);
  if (!start_request(url, now)) {
    fail("Update server lookup failed");
    return false;
  }
  return true;
}
void net_https_poll(uint32_t now, int64_t utc) {
  if (state != HTTPS_RUNNING || !client) {
    return;
  }
  update_tls_set_time(utc);
  update_tls_set_milliseconds(now);
  if (client->socket_error) {
    fail("Update connection failed");
    return;
  }
  if ((uint32_t)(now - client->started) >= 300000 ||
      (uint32_t)(now - client->progressed) >= 30000) {
    fail("Update request timed out");
    return;
  }
  if (!client->connected) {
    return;
  }
  if (client->phase == 0) {
    size_t buffered = client->received_size;
    int result = mbedtls_ssl_handshake_step(&client->ssl);
    if (result && result != MBEDTLS_ERR_SSL_WANT_READ &&
        result != MBEDTLS_ERR_SSL_WANT_WRITE) {
      fail("HTTPS verification failed; check clock");
      return;
    }
    if (!result || buffered != client->received_size) {
      client->progressed = now;
    }
    if (mbedtls_ssl_is_handshake_over(&client->ssl)) {
      client->phase = 1;
      const char *suite = mbedtls_ssl_get_ciphersuite(&client->ssl);
      snprintf(negotiated,
               sizeof(negotiated),
               "%s %s",
               mbedtls_ssl_get_version(&client->ssl),
               suite ? suite : "unknown");
    }
    return;
  }
  if (client->phase == 1) {
    int result = mbedtls_ssl_write(
        &client->ssl,
        (const unsigned char *)client->request + client->request_sent,
        client->request_size - client->request_sent);
    if (result == MBEDTLS_ERR_SSL_WANT_READ ||
        result == MBEDTLS_ERR_SSL_WANT_WRITE) {
      return;
    }
    if (result <= 0) {
      fail("Update request failed");
      return;
    }
    client->request_sent += result;
    client->progressed = now;
    if (client->request_sent == client->request_size) {
      client->phase = 2;
    }
    return;
  }
  int count = mbedtls_ssl_read(
      &client->ssl, client->plaintext, sizeof(client->plaintext));
  if (count == MBEDTLS_ERR_SSL_WANT_READ ||
      count == MBEDTLS_ERR_SSL_WANT_WRITE) {
    return;
  }
  if (count <= 0) {
    fail("Update download was interrupted");
    return;
  }
  client->progressed = now;
  if (!update_http_feed(&client->response, client->plaintext, count)) {
    fail(client->response.status == 404 ? "No update manifest published yet"
                                        : "Invalid update server response");
    return;
  }
  if (client->response.redirect) {
    // response is reset below; preserve Location in a separate owned buffer.
    strcpy(client->redirect_url, client->response.location);
    socket_close();
    if (++client->redirects > 4) {
      fail("Too many update redirects");
      return;
    }
    update_http_init(
        &client->response, client->response.body, client->response.capacity);
    if (!start_request(client->redirect_url, now)) {
      fail("Update redirect refused");
    }
  } else if (client->response.complete) {
    completed_size = client->response.size;
    destroy();
    state = HTTPS_DONE;
  }
}
HttpsState net_https_state(void) {
  return state;
}
size_t net_https_received(void) {
  return client ? client->response.size : completed_size;
}
size_t net_https_size(void) {
  return completed_size;
}
const char *net_https_error(void) {
  return error ? error : "Update failed";
}
const char *net_https_negotiated(void) {
  return negotiated;
}
