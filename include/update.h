/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UPDATE_IMAGE_MAX (4u * 1024u * 1024u)
#define UPDATE_MANIFEST_MAX 1024u
#define UPDATE_PATH_MAX 256u
#define UPDATE_VERSION_MAX 32u
#define UPDATE_MANIFEST_URL \
  "https://github.com/reanimus/firmftp/releases/latest/download/update.json"

typedef struct {
  uint32_t part[3];
} UpdateVersion;
typedef struct {
  char version[UPDATE_VERSION_MAX];
  uint32_t size;
  uint8_t sha256[32];
} UpdateManifest;

// Stable X.Y.Z only. No implicit downgrades, lexical comparison or prereleases.
bool update_version_parse(const char *text, UpdateVersion *version);
int update_version_compare(const UpdateVersion *left,
                           const UpdateVersion *right);
// Strict bounded schema; duplicates, unknown fields and escaped strings fail.
bool update_manifest_parse(const void *bytes,
                           size_t size,
                           UpdateManifest *manifest);
// Validate manifest/section hashes and Luma-compatible load destinations and
// entrypoints, plus bounded file reads. Does not impose the running linker map.
// UPDATE_IMAGE_MAX remains a separate download/resource limit.
bool update_image_valid(const void *bytes,
                        size_t size,
                        const UpdateManifest *manifest);
// Normalize loader SD prefixes; reject other volumes and ambiguous components.
// Input is bounded and must contain its NUL within size. Output is always
// cleared on failure. No default path is guessed.
bool update_launch_path(const char *input,
                        size_t size,
                        char output[UPDATE_PATH_MAX]);
