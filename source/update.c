/* SPDX-License-Identifier: GPL-3.0-only */
#include "update.h"
#include "digest.h"
#include <string.h>
#include <stdlib.h>

bool update_version_parse(const char *text, UpdateVersion *version) {
  if (!text || !version) {
    return false;
  }
  for (unsigned i = 0; i < 3; ++i) {
    if (*text < '0' || *text > '9' ||
        (*text == '0' && text[1] >= '0' && text[1] <= '9')) {
      return false;
    }
    uint32_t value = 0;
    do {
      unsigned digit = *text++ - '0';
      if (value > (UINT32_MAX - digit) / 10) {
        return false;
      }
      value = value * 10 + digit;
    } while (*text >= '0' && *text <= '9');
    version->part[i] = value;
    if (i < 2 && *text++ != '.') {
      return false;
    }
  }
  return !*text;
}
int update_version_compare(const UpdateVersion *left,
                           const UpdateVersion *right) {
  for (unsigned i = 0; i < 3; ++i) {
    if (left->part[i] != right->part[i]) {
      return left->part[i] > right->part[i] ? 1 : -1;
    }
  }
  return 0;
}

static void whitespace(const char **cursor) {
  while (**cursor == ' ' || **cursor == '\n' || **cursor == '\r' ||
         **cursor == '\t') {
    ++*cursor;
  }
}
static bool punctuation(const char **cursor, char wanted) {
  whitespace(cursor);
  if (**cursor != wanted) {
    return false;
  }
  ++*cursor;
  return true;
}
static bool string_value(const char **cursor, char *output, size_t capacity) {
  if (!punctuation(cursor, '"')) {
    return false;
  }
  size_t size = 0;
  while (**cursor && **cursor != '"') {
    unsigned char byte = *(*cursor)++;
    if (byte < 32 || byte > 126 || byte == '\\' || size + 1 >= capacity) {
      return false;
    }
    output[size++] = byte;
  }
  output[size] = 0;
  return punctuation(cursor, '"');
}
static bool number_value(const char **cursor, uint32_t *output) {
  whitespace(cursor);
  if (**cursor < '0' || **cursor > '9') {
    return false;
  }
  if (**cursor == '0' && (*cursor)[1] >= '0' && (*cursor)[1] <= '9') {
    return false;
  }
  *output = 0;
  do {
    unsigned digit = *(*cursor)++ - '0';
    if (*output > (UINT32_MAX - digit) / 10) {
      return false;
    }
    *output = *output * 10 + digit;
  } while (**cursor >= '0' && **cursor <= '9');
  return true;
}
static int hex(char byte) {
  return byte >= '0' && byte <= '9'   ? byte - '0'
         : byte >= 'a' && byte <= 'f' ? byte - 'a' + 10
                                      : -1;
}
bool update_manifest_parse(const void *bytes,
                           size_t size,
                           UpdateManifest *manifest) {
  if (!bytes || !manifest || !size || size > UPDATE_MANIFEST_MAX ||
      memchr(bytes, 0, size)) {
    return false;
  }
  char text[UPDATE_MANIFEST_MAX + 1];
  memcpy(text, bytes, size);
  text[size] = 0;
  UpdateManifest parsed = {0};
  const char *cursor = text;
  unsigned seen = 0;
  if (!punctuation(&cursor, '{')) {
    return false;
  }
  for (unsigned i = 0; i < 4; ++i) {
    char key[16], hash[65];
    if ((i && !punctuation(&cursor, ',')) ||
        !string_value(&cursor, key, sizeof(key)) ||
        !punctuation(&cursor, ':')) {
      return false;
    }
    unsigned bit = 0;
    if (!strcmp(key, "schema")) {
      uint32_t schema;
      bit = 1;
      if (!number_value(&cursor, &schema) || schema != 1) {
        return false;
      }
    } else if (!strcmp(key, "version")) {
      bit = 2;
      UpdateVersion version;
      if (!string_value(&cursor, parsed.version, sizeof(parsed.version)) ||
          !update_version_parse(parsed.version, &version)) {
        return false;
      }
    } else if (!strcmp(key, "size")) {
      bit = 4;
      if (!number_value(&cursor, &parsed.size) || parsed.size < 512 ||
          parsed.size > UPDATE_IMAGE_MAX) {
        return false;
      }
    } else if (!strcmp(key, "sha256")) {
      bit = 8;
      if (!string_value(&cursor, hash, sizeof(hash)) || strlen(hash) != 64) {
        return false;
      }
      for (unsigned j = 0; j < 32; ++j) {
        int high = hex(hash[2 * j]), low = hex(hash[2 * j + 1]);
        if (high < 0 || low < 0) {
          return false;
        }
        parsed.sha256[j] = (high << 4) | low;
      }
    } else {
      return false;
    }
    if (seen & bit) {
      return false;
    }
    seen |= bit;
  }
  if (seen != 15 || !punctuation(&cursor, '}')) {
    return false;
  }
  whitespace(&cursor);
  if (*cursor) {
    return false;
  }
  *manifest = parsed;
  return true;
}
static uint32_t little32(const uint8_t *bytes) {
  return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
         (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}
bool update_image_valid(const void *bytes,
                        size_t size,
                        const UpdateManifest *manifest) {
  if (!bytes || !manifest || size != manifest->size || size <= 512 ||
      size > UPDATE_IMAGE_MAX) {
    return false;
  }
  const uint8_t *image = bytes;
  uint8_t digest[32];
  if (memcmp(image, "FIRM", 4) || !sha256_hash(image, size, digest) ||
      memcmp(digest, manifest->sha256, 32)) {
    return false;
  }
  // Follow Luma's homebrew checkFirm contract, not this build's linker map.
  // Reference: Luma3DS c7790ee1d79574471f948e1078bb6f2c5c620e9b,
  // arm9/source/firm.c (also unchanged in v13.4). End addresses below are
  // exclusive for loaded bytes. Luma's staging overlap test includes endpoints.
  static const uint32_t lower[] = {
      0x08000000, 0x18000000, 0x1ff00000, 0x20000000};
  static const uint32_t upper[] = {
      0x08100000, 0x18600000, 0x1ffffc00, 0x28000000};
  const uint32_t staging_start = 0x20001000;
  uint32_t loaded_size = 512;
  for (unsigned i = 0; i < 4; ++i) {
    uint32_t length = little32(image + 64 + 48 * i + 8);
    // Bound the sum before addition; malformed lengths cannot wrap it.
    if (length > size - loaded_size) {
      return false;
    }
    loaded_size += length;
  }
  uint32_t staging_end = staging_start + loaded_size;
  uint32_t arm9_entry = little32(image + 12);
  uint32_t arm11_entry = little32(image + 8);
  bool arm9_found = false, arm11_found = arm11_entry == 0;
  if (!arm9_entry) {
    return false;
  }
  for (unsigned i = 0; i < 4; ++i) {
    const uint8_t *section = image + 64 + 48 * i;
    uint32_t offset = little32(section), address = little32(section + 4),
             length = little32(section + 8);
    if (!length) {
      continue;
    }
    // Luma skips empty slots and permits arbitrary section ordering. Explicit
    // file bounds are additional parser safety: never hash outside the buffer.
    if (offset < 512 || (offset & 511) || (length & 511) || (address & 3) ||
        offset > size || length > size - offset ||
        length > UINT32_MAX - address) {
      return false;
    }
    uint32_t end = address + length;
    bool allowed = false;
    for (unsigned region = 0; region < 4; ++region) {
      allowed |= address >= lower[region] && end <= upper[region];
    }
    if (!allowed || (address <= staging_end && end >= staging_start)) {
      return false;
    }
    if (!sha256_hash(image + offset, length, digest) ||
        memcmp(digest, section + 16, 32)) {
      return false;
    }
    // Entry points may belong to any loaded section; ARM11 is optional. The
    // copy-method word and section-to-section overlap are not rejected by Luma.
    arm9_found |= arm9_entry >= address && arm9_entry < end;
    arm11_found |= arm11_entry >= address && arm11_entry < end;
  }
  return arm9_found && arm11_found;
}
bool update_launch_path(const char *input,
                        size_t size,
                        char output[UPDATE_PATH_MAX]) {
  if (!output) {
    return false;
  }
  output[0] = 0;
  if (!input || !memchr(input, 0, size)) {
    return false;
  }
  const char *relative;
  if (!strncmp(input, "sdmc:/", 6)) {
    relative = input + 6;
  } else if (!strncmp(input, "sd:/", 4)) {
    relative = input + 4;
  } else {
    return false;
  }
  size_t length = strlen(relative);
  if (length < 6 || length + 6 >= UPDATE_PATH_MAX ||
      strcmp(relative + length - 5, ".firm")) {
    return false;
  }
  // Refuse path aliases and reserved FAT characters instead of guessing.
  const char *component = relative;
  for (const char *p = relative;; ++p) {
    unsigned char byte = *p;
    if (!byte || byte == '/') {
      if (p == component || (p - component == 1 && component[0] == '.') ||
          (p - component == 2 && component[0] == '.' && component[1] == '.') ||
          p[-1] == ' ' || p[-1] == '.') {
        return false;
      }
      component = p + 1;
      if (!byte) {
        break;
      }
    } else if (byte < 32 || strchr("\\:*?\"<>|", byte)) {
      return false;
    }
  }
  memcpy(output, "sdmc:/", 6);
  memcpy(output + 6, relative, length + 1);
  return true;
}
