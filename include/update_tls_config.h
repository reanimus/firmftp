/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
// Manual updater: a certificate-authenticated TLS client and nothing else.
// TLS 1.3 is preferred and TLS 1.2 remains for servers that lack it. Both use
// ephemeral (EC)DHE with an AEAD cipher; net_https.c lists the exact suites
// and groups. The primitives are selected in wifi_crypto_config.h.
#define MBEDTLS_SSL_CLI_C
#define MBEDTLS_SSL_TLS_C
#define MBEDTLS_SSL_PROTO_TLS1_2
#define MBEDTLS_KEY_EXCHANGE_ECDHE_RSA_ENABLED
#define MBEDTLS_KEY_EXCHANGE_ECDHE_ECDSA_ENABLED
#define MBEDTLS_SSL_SERVER_NAME_INDICATION
#define MBEDTLS_SSL_EXTENDED_MASTER_SECRET
// TLS 1.3 authenticates the server by certificate only. Pre-shared keys,
// session tickets and early data stay off: every request opens one fresh
// connection, so resumption would add state without saving a handshake. A
// ticket the server sends anyway is read and discarded by the library.
#define MBEDTLS_SSL_PROTO_TLS1_3
#define MBEDTLS_SSL_TLS1_3_KEY_EXCHANGE_MODE_EPHEMERAL_ENABLED
// Required by the library's TLS 1.3 certificate verification.
#define MBEDTLS_SSL_KEEP_PEER_CERTIFICATE
// Looks like a TLS 1.2 session to home routers and other middleboxes.
#define MBEDTLS_SSL_TLS1_3_COMPATIBILITY_MODE
#define MBEDTLS_X509_USE_C
#define MBEDTLS_X509_CRT_PARSE_C
#define MBEDTLS_X509_RSASSA_PSS_SUPPORT
#define MBEDTLS_SSL_IN_CONTENT_LEN 16384
#define MBEDTLS_SSL_OUT_CONTENT_LEN 2048
