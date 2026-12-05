/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define UPDATE_URL_MAX 2048u
#define UPDATE_HEADERS_MAX 8192u
// Only HTTPS GitHub release hosts. No userinfo, ports, fragments or
// credentials.
bool update_https_url(const char *url,
                      char host[64],
                      char path[UPDATE_URL_MAX]);
typedef struct {
  char headers[UPDATE_HEADERS_MAX];
  char location[UPDATE_URL_MAX];
  uint8_t *body;  // Borrowed until completion/cancellation.
  size_t capacity, size, header_size, content_length, chunk_remaining;
  unsigned status, state;
  bool chunked, complete, failed, redirect;
} UpdateHttp;
void update_http_init(UpdateHttp *response, void *body, size_t capacity);
bool update_http_feed(UpdateHttp *response, const void *data, size_t size);
