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
          parsed.size > UPDATE_IMAGE_MAX || (parsed.size & 511)) {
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
  if (!bytes || !manifest || size != manifest->size || size < 512 ||
      size > UPDATE_IMAGE_MAX || (size & 511)) {
    return false;
  }
  const uint8_t *image = bytes;
  uint8_t digest[32];
  if (memcmp(image, "FIRM", 4) || !sha256_hash(image, size, digest) ||
      memcmp(digest, manifest->sha256, 32)) {
    return false;
  }
  // This updater installs the project's four-section layout. Each section is
  // fully hashed, lies within the file and an allowed RAM window, and cannot
  // overlap another section. New layout families require an updater release.
  const uint32_t lower[4] = {0x08000000, 0x1ff89000, 0x1ff00000, 0x27f00000};
  const uint32_t upper[4] = {0x080f0000, 0x1ffff000, 0x1ff7f000, 0x27f80000};
  // Both the older constants-only image and the code/assets image are valid.
  // Never admit the guarded stack or the gap between these reservations.
  uint32_t end = 512, used = 0;
  bool arm9 = false, arm11 = false;
  for (unsigned i = 0; i < 4; ++i) {
    const uint8_t *section = image + 64 + 48 * i;
    uint32_t offset = little32(section), address = little32(section + 4),
             length = little32(section + 8);
    if (!length || (offset & 511) || (length & 511) || offset < end ||
        offset > size || length > size - offset || little32(section + 12) > 2) {
      return false;
    }
    unsigned region;
    for (region = 0; region < 4; ++region) {
      if (address >= lower[region] && address < upper[region] &&
          length <= upper[region] - address) {
        break;
      }
    }
    if (region == 4 && address >= 0x27c00000 && address < 0x27e00000 &&
        length <= 0x27e00000 - address) {
      region = 3;
    }
    if (region == 4 || (used & (1u << region))) {
      return false;
    }
    used |= 1u << region;
    if (!sha256_hash(image + offset, length, digest) ||
        memcmp(digest, section + 16, 32)) {
      return false;
    }
    uint32_t entry = little32(image + (region == 0 ? 12 : 8));
    if (region == 0) {
      arm9 = entry >= address && entry < address + length && !(entry & 3);
    }
    if (region == 1) {
      arm11 = entry >= address && entry < address + length && !(entry & 3);
    }
    end = offset + length;
  }
  return used == 15 && arm9 && arm11 && end == size;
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
