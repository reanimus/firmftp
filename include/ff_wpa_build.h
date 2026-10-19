/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>

// No EAP/enterprise, TLS, WPS, P2P, FT, SAE or control sockets.
#define CONFIG_NO_STDOUT_DEBUG
#define CONFIG_NO_WPA_MSG
#define CONFIG_NO_RANDOM_POOL
#define CONFIG_WEP
#define CONFIG_CRYPTO_INTERNAL
#define CONFIG_NO_LINUX_PACKET_SOCKET_WAR
void *ff_wpa_malloc(size_t n);
void *ff_wpa_realloc(void *p, size_t n);
void ff_wpa_free(void *p);
char *ff_wpa_strdup(const char *s);
#define os_malloc ff_wpa_malloc
#define os_realloc ff_wpa_realloc
#define os_free ff_wpa_free
#define os_strdup ff_wpa_strdup

#ifdef __3DS__
#define CONFIG_FIRMFTP
#define __BYTE_ORDER __BYTE_ORDER__
#define __LITTLE_ENDIAN __ORDER_LITTLE_ENDIAN__
#define __BIG_ENDIAN __ORDER_BIG_ENDIAN__
#define bswap_16 __builtin_bswap16
#define bswap_32 __builtin_bswap32
#define bswap_64 __builtin_bswap64
#include "lwip/inet.h"
#include <sys/time.h>
#endif
