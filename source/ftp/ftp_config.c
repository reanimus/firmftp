/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ftp.h"
#include <string.h>

static bool number(const char *p, uint16_t *out) {
  unsigned n = 0;
  if (!*p || strlen(p) > 5) {
    return false;
  }
  for (; *p; ++p) {
    if (*p < '0' || *p > '9' || n > 6553) {
      return false;
    }
    n = n * 10 + (unsigned)(*p - '0');
  }
  if (!n || n > 65535) {
    return false;
  }
  *out = (uint16_t)n;
  return true;
}

bool ftp_hostname(const char *name) {
  if (!name) {
    return false;
  }
  size_t length = strlen(name);
  if (!length || length > 63 || name[0] == '-' || name[length - 1] == '-') {
    return false;
  }
  for (size_t i = 0; i < length; ++i) {
    unsigned char c = (unsigned char)name[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '-')) {
      return false;
    }
  }
  return true;
}

bool ftp_config(const uint8_t *p, size_t n, FtpConfig *out) {
  if (!out) {
    return false;
  }
  memset(out, 0, sizeof(*out));
  if (!p || !n || n > 512) {
    return false;
  }
  FtpConfig c = {0};
  unsigned seen = 0;
  bool ok = false;
  char line[128] = {0};
  for (size_t pos = 0; pos < n;) {
    size_t end = pos;
    while (end < n && p[end] != '\n') {
      ++end;
    }
    size_t k = end - pos;
    if (k && p[pos + k - 1] == '\r') {
      --k;
    }
    if (k >= sizeof(line)) {
      goto done;
    }
    memcpy(line, p + pos, k);
    line[k] = 0;
    pos = end < n ? end + 1 : end;
    for (size_t i = 0; i < k; ++i) {
      if ((unsigned char)line[i] < 32 || (unsigned char)line[i] > 126) {
        goto done;
      }
    }
    if (!k || line[0] == '#') {
      continue;
    }
    char *v = strchr(line, '=');
    if (!v) {
      goto done;
    }
    *v++ = 0;
    unsigned bit;
    if (!strcmp(line, "schema")) {
      bit = 1;
      if (strcmp(v, "m4-v1")) {
        goto done;
      }
    } else if (!strcmp(line, "export_root")) {
      bit = 2;
      if (!ftp_root(v)) {
        goto done;
      }
      strcpy(c.root, v);
    } else if (!strcmp(line, "mode")) {
      bit = 4;
      if (strcmp(v, "ftp") && strcmp(v, "memory")) {
        goto done;
      }
      c.memory = !strcmp(v, "memory");
    } else if (!strcmp(line, "username")) {
      bit = 8;
      if (!*v || strlen(v) > 32 || strchr(v, ':')) {
        goto done;
      }
      strcpy(c.user, v);
    } else if (!strcmp(line, "password")) {
      bit = 16;
      if (!*v || strlen(v) > 64) {
        goto done;
      }
      strcpy(c.password, v);
    } else if (!strcmp(line, "port")) {
      bit = 32;
      if (!number(v, &c.port)) {
        goto done;
      }
    } else if (!strcmp(line, "passive_first")) {
      bit = 64;
      if (!number(v, &c.first)) {
        goto done;
      }
    } else if (!strcmp(line, "passive_last")) {
      bit = 128;
      if (!number(v, &c.last)) {
        goto done;
      }
    } else if (!strcmp(line, "max_sessions")) {
      bit = 256;
      if (!number(v, &c.sessions)) {
        goto done;
      }
    } else if (!strcmp(line, "allow_writes")) {
      bit = 512;
      if (strcmp(v, "0") && strcmp(v, "1")) {
        goto done;
      }
      c.writes = *v == '1';
    } else if (!strcmp(line, "mdns_hostname")) {
      bit = 2048;
      if (*v && !ftp_hostname(v)) {
        goto done;
      }
      strcpy(c.mdns_hostname, v);
    } else if (!strcmp(line, "upload_mode")) {
      bit = 1024;
      if (strcmp(v, "staged") && strcmp(v, "direct")) {
        goto done;
      }
      c.direct_uploads = !strcmp(v, "direct");
    } else {
      goto done;
    }
    if (seen & bit) {
      goto done;
    }
    seen |= bit;
  }
  if ((seen & 511) != 511 || c.port < 1024 || c.first < 1024 || !c.sessions ||
      c.sessions > FTP_MAX_SESSIONS || c.last < c.first ||
      c.last - c.first > 255 || c.last - c.first + 1 < c.sessions ||
      (c.port >= c.first && c.port <= c.last)) {
    goto done;
  }
  *out = c;
  ok = true;
done:
  {
    volatile uint8_t *q = (volatile uint8_t *)&c;
    for (size_t i = 0; i < sizeof(c); ++i) {
      q[i] = 0;
    }
    volatile char *q2 = line;
    for (size_t i = 0; i < sizeof(line); ++i) {
      q2[i] = 0;
    }
  }
  return ok;
}

bool ftp_upload_unlock(FtpConfig *session_config) {
  if (!session_config || !session_config->writes || session_config->memory) {
    return false;
  }
  session_config->unlocked = true;
  return true;
}

// Reserved 8.3 names have no alternate generated short alias on FAT. Never
// infer ownership from this pattern: only successful exclusive creation owns
// it.
bool ftp_upload_temp_name(const char *p) {
  if (strlen(p) != 12 ||
      (p[0] != 'F' && p[0] != 'f' && p[0] != 'B' && p[0] != 'b') ||
      p[8] != '.') {
    return false;
  }
  for (unsigned i = 1; i < 8; ++i) {
    if (!((p[i] >= '0' && p[i] <= '9') || (p[i] >= 'a' && p[i] <= 'f') ||
          (p[i] >= 'A' && p[i] <= 'F'))) {
      return false;
    }
  }
  return (p[9] == 'T' || p[9] == 't') && (p[10] == 'M' || p[10] == 'm') &&
         (p[11] == 'P' || p[11] == 'p');
}

// Strict Unicode scalar UTF-8; control characters are never valid path text.
// Preserve spelling; no normalization or percent decoding.
bool ftp_utf8(const char *text) {
  const unsigned char *p = (const unsigned char *)text;
  while (*p) {
    uint32_t c = *p++;
    unsigned count;
    uint32_t minimum;
    if (c < 128) {
      if (c < 32 || c == 127) {
        return false;
      }
      continue;
    }
    if (c >= 0xc2 && c <= 0xdf) {
      c &= 31;
      count = 1;
      minimum = 0x80;
    } else if (c >= 0xe0 && c <= 0xef) {
      c &= 15;
      count = 2;
      minimum = 0x800;
    } else if (c >= 0xf0 && c <= 0xf4) {
      c &= 7;
      count = 3;
      minimum = 0x10000;
    } else {
      return false;
    }
    while (count--) {
      if ((*p & 0xc0) != 0x80) {
        return false;
      }
      c = (c << 6) | (*p++ & 63);
    }
    if (c < minimum || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff) ||
        (c >= 0x80 && c <= 0x9f)) {
      return false;
    }
  }
  return true;
}

bool ftp_name(const char *p) {
  size_t n = strlen(p);
  if (!ftp_utf8(p) || ftp_upload_temp_name(p) || !n || n >= FTP_NAME ||
      p[n - 1] == '.' || p[n - 1] == ' ') {
    return false;
  }
  unsigned units = 0;
  for (size_t i = 0; i < n; ++i) {
    unsigned char c = (unsigned char)p[i];
    if (c < 32 || strchr("/:\\\"*?<>|", c)) {
      return false;
    }
    if ((c & 0xc0) != 0x80) {
      units += c >= 0xf0 ? 2 : 1;
    }
  }
  if (units > 255) {
    return false;
  }
  return strcmp(p, ".") && strcmp(p, "..");
}

bool ftp_path(const char *cwd, const char *in, char out[FTP_PATH]) {
  char tmp[FTP_PATH];
  size_t used = 1;
  tmp[0] = '/';
  tmp[1] = 0;
  if (!cwd || !in || strlen(in) >= FTP_PATH || strlen(cwd) >= FTP_PATH ||
      cwd[0] != '/') {
    return false;
  }
  if (*in != '/') {
    used = strlen(cwd);
    memcpy(tmp, cwd, used + 1);
  }
  while (*in) {
    while (*in == '/') {
      ++in;
    }
    if (!*in) {
      break;
    }
    const char *end = strchr(in, '/');
    size_t n = end ? (size_t)(end - in) : strlen(in);
    if (n == 1 && *in == '.') {
    } else if (n == 2 && !memcmp(in, "..", 2)) {
      if (used == 1) {
        return false;
      }
      while (used > 1 && tmp[used - 1] != '/') {
        --used;
      }
      if (used > 1) {
        --used;
      }
      tmp[used] = 0;
    } else {
      if (n >= FTP_NAME || used + (used > 1) + n >= FTP_PATH) {
        return false;
      }
      if (used > 1) {
        tmp[used++] = '/';
      }
      memcpy(tmp + used, in, n);
      tmp[used + n] = 0;
      if (!ftp_name(tmp + used)) {
        return false;
      }
      used += n;
    }
    in += n;
  }
  memcpy(out, tmp, used + 1);
  return true;
}

// Root syntax is independent of the virtual FTP namespace: existing directory
// names may include the reserved upload-temp pattern, but no path normalization
// or other volume is accepted. Sensitive locations are warnings, not denials.
bool ftp_root(const char *root) {
  if (!root) {
    return false;
  }
  size_t n = strlen(root);
  if (n < 4 || n >= FTP_ROOT_MAX || memcmp(root, "sd:/", 4) ||
      root[n - 1] != '/') {
    return false;
  }
  for (size_t start = 4; start < n;) {
    size_t end = start;
    while (end < n && root[end] != '/') {
      ++end;
    }
    size_t k = end - start;
    if (!k || root[end - 1] == '.' || root[end - 1] == ' ') {
      return false;
    }
    for (size_t i = start; i < end; ++i) {
      if ((unsigned char)root[i] < 32 || (unsigned char)root[i] > 126 ||
          strchr(":\\\"*?<>|", root[i])) {
        return false;
      }
    }
    start = end + 1;
  }
  return true;
}

bool ftp_root_sensitive(const char *root) {
  if (!ftp_root(root)) {
    return false;
  }
  if (!strcmp(root, "sd:/")) {
    return true;
  }
  char path[FTP_ROOT_MAX];
  strcpy(path, root + 3);
  path[strlen(path) - 1] = 0;
  for (char *p = path; *p; ++p) {
    if (*p >= 'A' && *p <= 'Z') {
      *p = (char)(*p - 'A' + 'a');
    }
  }
  const char *protected[] = {"/3ds/firmftp", "/luma/payloads"};
  if (!strcmp(path, "/3ds") || !strcmp(path, "/luma")) {
    return true;
  }
  for (unsigned i = 0; i < 2; ++i) {
    size_t k = strlen(protected[i]);
    if (!strncmp(path, protected[i], k) && (!path[k] || path[k] == '/')) {
      return true;
    }
  }
  return false;
}
