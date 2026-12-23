/* SPDX-License-Identifier: GPL-3.0-only */
#include "update_http.h"
#include <string.h>
#include <ctype.h>
#include <limits.h>

bool update_https_url(const char *url,
                      char host[64],
                      char path[UPDATE_URL_MAX]) {
  if (!url || strncmp(url, "https://", 8) || strlen(url) >= UPDATE_URL_MAX) {
    return false;
  }
  const char *slash = strchr(url + 8, '/');
  if (!slash || slash - (url + 8) >= 64) {
    return false;
  }
  size_t length = slash - (url + 8);
  memcpy(host, url + 8, length);
  host[length] = 0;
  if (strcmp(host, "github.com") &&
      strcmp(host, "release-assets.githubusercontent.com") &&
      strcmp(host, "objects.githubusercontent.com")) {
    return false;
  }
  for (const char *p = slash; *p; ++p) {
    if ((unsigned char)*p <= 32 || (unsigned char)*p >= 127 || *p == '#' ||
        *p == '\\') {
      return false;
    }
  }
  strcpy(path, slash);
  return true;
}
void update_http_init(UpdateHttp *response, void *body, size_t capacity) {
  memset(response, 0, sizeof(*response));
  response->body = body;
  response->capacity = capacity;
}
static bool equal(const char *left, const char *right) {
  while (*left && *right) {
    if (tolower((unsigned char)*left++) != tolower((unsigned char)*right++)) {
      return false;
    }
  }
  return !*left && !*right;
}
static bool unsigned_number(const char *text, unsigned base, size_t *value) {
  if (!*text) {
    return false;
  }
  *value = 0;
  for (; *text; ++text) {
    unsigned digit =
        *text >= '0' && *text <= '9'   ? (unsigned)(*text - '0')
        : *text >= 'a' && *text <= 'f' ? (unsigned)(*text - 'a') + 10
        : *text >= 'A' && *text <= 'F' ? (unsigned)(*text - 'A') + 10
                                       : base;
    if (digit >= base || *value > (SIZE_MAX - digit) / base) {
      return false;
    }
    *value = *value * base + digit;
  }
  return true;
}
static bool parse_headers(UpdateHttp *response) {
  char *line = response->headers, *next = strstr(line, "\r\n");
  if (!next) {
    return false;
  }
  *next = 0;
  if ((strncmp(line, "HTTP/1.1 ", 9) && strncmp(line, "HTTP/1.0 ", 9)) ||
      strlen(line) < 12 || (line[12] && line[12] != ' ')) {
    return false;
  }
  for (unsigned i = 9; i < 12; ++i) {
    if (line[i] < '0' || line[i] > '9') {
      return false;
    }
    response->status = response->status * 10 + line[i] - '0';
  }
  bool length_seen = false, location_seen = false;
  while (*(line = next + 2)) {
    if (!strcmp(line, "\r\n")) {
      break;
    }
    next = strstr(line, "\r\n");
    if (!next) {
      return false;
    }
    *next = 0;
    char *colon = strchr(line, ':');
    if (!colon || colon == line) {
      return false;
    }
    *colon++ = 0;
    while (*colon == ' ' || *colon == '\t') {
      ++colon;
    }
    char *end = colon + strlen(colon);
    while (end > colon && (end[-1] == ' ' || end[-1] == '\t')) {
      *--end = 0;
    }
    if (equal(line, "content-length")) {
      if (length_seen ||
          !unsigned_number(colon, 10, &response->content_length)) {
        return false;
      }
      length_seen = true;
    } else if (equal(line, "transfer-encoding")) {
      if (response->chunked || !equal(colon, "chunked")) {
        return false;
      }
      response->chunked = true;
    } else if (equal(line, "content-encoding")) {
      if (!equal(colon, "identity")) {
        return false;
      }
    } else if (equal(line, "location")) {
      if (location_seen || strlen(colon) >= sizeof(response->location)) {
        return false;
      }
      strcpy(response->location, colon);
      location_seen = true;
    }
  }
  if (response->chunked && length_seen) {
    return false;
  }
  if (response->status == 301 || response->status == 302 ||
      response->status == 303 || response->status == 307 ||
      response->status == 308) {
    response->redirect = location_seen;
    response->complete = location_seen;
    return location_seen;
  }
  if (response->status != 200 || (!length_seen && !response->chunked) ||
      (length_seen && response->content_length > response->capacity)) {
    return false;
  }
  response->state = response->chunked ? 2 : 1;
  response->header_size = 0;
  if (length_seen && !response->content_length) {
    response->complete = true;
  }
  return true;
}
bool update_http_feed(UpdateHttp *response, const void *data, size_t size) {
  if (!response || !data || response->failed || response->complete) {
    return false;
  }
  const uint8_t *bytes = data;
  for (size_t i = 0; i < size; ++i) {
    uint8_t byte = bytes[i];
    if (response->state == 0 || response->state == 2 || response->state == 5) {
      if (!byte ||
          (byte < 32 && byte != '\r' && byte != '\n' && byte != '\t') ||
          response->header_size + 1 >= sizeof(response->headers)) {
        goto bad;
      }
      response->headers[response->header_size++] = byte;
      response->headers[response->header_size] = 0;
      if (response->state == 0 && response->header_size >= 4 &&
          !memcmp(
              response->headers + response->header_size - 4, "\r\n\r\n", 4)) {
        if (!parse_headers(response)) {
          goto bad;
        }
        if (response->redirect) {
          return true;
        }  // Redirect bodies are never used.
      } else if (response->state != 0 && response->header_size >= 2 &&
                 !memcmp(response->headers + response->header_size - 2,
                         "\r\n",
                         2)) {
        if (response->state == 5) {
          if (response->header_size != 2) {
            goto bad;
          }  // No trailer fields in our release assets.
          response->complete = true;
        } else {
          response->headers[response->header_size - 2] = 0;
          if (!unsigned_number(
                  response->headers, 16, &response->chunk_remaining) ||
              response->chunk_remaining > response->capacity - response->size) {
            goto bad;
          }
          response->state = response->chunk_remaining ? 3 : 5;
        }
        response->header_size = 0;
      }
    } else if (response->state == 1 || response->state == 3) {
      if (response->size >= response->capacity) {
        goto bad;
      }
      response->body[response->size++] = byte;
      if (response->state == 1 && response->size == response->content_length) {
        response->complete = true;
      }
      if (response->state == 3 && !--response->chunk_remaining) {
        response->state = 4;
        response->header_size = 0;
      }
    } else if (response->state == 4) {
      if (byte != (response->header_size ? '\n' : '\r')) {
        goto bad;
      }
      if (++response->header_size == 2) {
        response->header_size = 0;
        response->state = 2;
      }
    }
    if (response->complete && i + 1 != size) {
      goto bad;
    }
  }
  return true;
bad:
  response->failed = true;
  return false;
}
