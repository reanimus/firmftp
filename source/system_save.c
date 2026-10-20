/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "system_save.h"
#include "nwm.h"
#include "tinycrypt/sha256.h"
#include <string.h>

// Read-only implementation of the documented DISA/DPFS/IVFC and SAVE layouts.
// See docs/SYSTEM-NETWORKS.md for provenance and deliberately unsupported
// input.
typedef struct {
  const uint8_t *bytes;
  size_t size;
  size_t block_size;
} SaveLevel;
typedef struct {
  SaveLevel levels[5];  // Master hash followed by the four IVFC levels.
  bool (*cancel)(void);
  SystemSaveError error;
} SavePartition;

static uint32_t le32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}
static uint64_t le64(const uint8_t *p) {
  return le32(p) | (uint64_t)le32(p + 4) << 32;
}
static bool range(size_t size, uint64_t offset, uint64_t length) {
  return offset <= size && length <= size - offset;
}
static bool magic(const uint8_t *p, const char *text, uint32_t version) {
  return !memcmp(p, text, 4) && le32(p + 4) == version;
}
static bool cancelled(SavePartition *partition) {
  if (partition->cancel && partition->cancel()) {
    partition->error = SYSTEM_SAVE_CANCELLED;
    return true;
  }
  return false;
}

// DPFS bits are MSB-first in little-endian words, not MSB-first bytes.
static bool copy_dpfs(const uint8_t *copies,
                      size_t size,
                      size_t block_size,
                      const uint8_t *selectors,
                      size_t selector_size,
                      uint8_t *output,
                      SavePartition *partition) {
  for (size_t offset = 0, bit = 0; offset < size; ++bit) {
    if (cancelled(partition) || !range(selector_size, (bit / 32) * 4, 4)) {
      return false;
    }
    unsigned copy = (le32(selectors + (bit / 32) * 4) >> (31 - bit % 32)) & 1;
    size_t bytes = size - offset < block_size ? size - offset : block_size;
    memcpy(output + offset, copies + copy * size + offset, bytes);
    offset += bytes;
  }
  return true;
}

static bool partition_open(const uint8_t *image,
                           size_t image_size,
                           const uint8_t *descriptor,
                           size_t descriptor_size,
                           uint64_t start,
                           uint64_t size,
                           uint8_t **workspace,
                           size_t *available,
                           SavePartition *out) {
  if (!range(image_size, start, size) || descriptor_size < 0x12c ||
      !magic(descriptor, "DIFI", 0x10000) || le64(descriptor + 8) != 0x44 ||
      le64(descriptor + 0x10) != 0x78 || le64(descriptor + 0x18) != 0xbc ||
      le64(descriptor + 0x20) != 0x50 || le64(descriptor + 0x28) != 0x10c ||
      !range(descriptor_size, 0x10c, le64(descriptor + 0x30)) ||
      le64(descriptor + 0x30) < 32 || descriptor[0x38] > 1 ||
      descriptor[0x39] > 1) {
    return false;
  }
  const uint8_t *ivfc = descriptor + 0x44, *dpfs = descriptor + 0xbc;
  if (!magic(ivfc, "IVFC", 0x20000) || !magic(dpfs, "DPFS", 0x10000) ||
      le32(ivfc + 8) != le64(descriptor + 0x30) || le32(ivfc + 0x70) != 0x78 ||
      le32(ivfc + 0x74)) {
    return false;
  }
  SaveLevel copies[3];
  size_t previous_end = 0;
  for (unsigned i = 0; i < 3; ++i) {
    const uint8_t *level = dpfs + 8 + 24 * i;
    uint64_t offset = le64(level), length = le64(level + 8);
    unsigned shift = le32(level + 16);
    if (!length || length > SYSTEM_SAVE_MAX || (i && shift < 2) || shift > 16 ||
        offset < previous_end || !range((size_t)size, offset, length * 2)) {
      return false;
    }
    copies[i] =
        (SaveLevel){image + start + offset, (size_t)length, 1u << shift};
    previous_end = (size_t)(offset + length * 2);
  }
  // Reserve both reconstructed levels together; each partition consumes at
  // most its on-disk extent. No allocations depend on unchecked header fields.
  size_t needed = copies[1].size + copies[2].size;
  if (needed > *available) {
    return false;
  }
  uint8_t *level2 = *workspace, *level3 = level2 + copies[1].size;
  *workspace += needed;
  *available -= needed;
  if (!copy_dpfs(copies[1].bytes,
                 copies[1].size,
                 copies[1].block_size,
                 copies[0].bytes + descriptor[0x39] * copies[0].size,
                 copies[0].size,
                 level2,
                 out) ||
      !copy_dpfs(copies[2].bytes,
                 copies[2].size,
                 copies[2].block_size,
                 level2,
                 copies[1].size,
                 level3,
                 out)) {
    return false;
  }
  out->levels[0] =
      (SaveLevel){descriptor + 0x10c, (size_t)le64(descriptor + 0x30), 0};
  previous_end = 0;
  for (unsigned i = 1; i <= 4; ++i) {
    const uint8_t *level = ivfc + 0x10 + (i - 1) * 24;
    uint64_t offset = le64(level), length = le64(level + 8);
    unsigned shift = le32(level + 16);
    bool external = i == 4 && descriptor[0x38];
    if (external) {
      offset = le64(descriptor + 0x3c);
    }
    if (!length || shift < 5 || shift > 16 ||
        (!external && offset < previous_end) ||
        !range(external ? (size_t)size : copies[2].size, offset, length)) {
      return false;
    }
    size_t blocks = ((size_t)length - 1) / (1u << shift) + 1;
    if (blocks > out->levels[i - 1].size / 32) {
      return false;
    }
    out->levels[i] = (SaveLevel){(external ? image + start : level3) + offset,
                                 (size_t)length,
                                 1u << shift};
    previous_end = (size_t)(offset + length);
  }
  return true;
}

// Verify only blocks actually read: unused SAVE allocation blocks may not have
// initialized hashes. Each recursive read walks one level closer to the trusted
// descriptor hash. Final partial blocks are hashed with zero padding.
static bool verified_read(SavePartition *partition,
                          unsigned level,
                          size_t offset,
                          void *output,
                          size_t size) {
  const SaveLevel *view = &partition->levels[level];
  if (!range(view->size, offset, size) || cancelled(partition)) {
    return false;
  }
  if (level && size) {
    size_t first = offset / view->block_size;
    size_t last = (offset + size - 1) / view->block_size;
    for (size_t block = first; block <= last; ++block) {
      uint8_t expected[32], hash[32];
      if (!verified_read(partition, level - 1, block * 32, expected, 32)) {
        return false;
      }
      size_t start = block * view->block_size;
      size_t bytes = view->size - start;
      if (bytes > view->block_size) {
        bytes = view->block_size;
      }
      struct tc_sha256_state_struct state;
      static const uint8_t zero[64] = {0};
      bool ok = tc_sha256_init(&state) &&
                tc_sha256_update(&state, view->bytes + start, bytes);
      for (size_t padding = view->block_size - bytes; ok && padding;) {
        size_t chunk = padding < sizeof(zero) ? padding : sizeof(zero);
        ok = tc_sha256_update(&state, zero, chunk);
        padding -= chunk;
      }
      ok = ok && tc_sha256_final(hash, &state);
      if (!ok || memcmp(hash, expected, 32)) {
        partition->error = SYSTEM_SAVE_HASH;
        return false;
      }
    }
  }
  memcpy(output, view->bytes + offset, size);
  return true;
}

typedef struct {
  SavePartition *metadata, *data;
  size_t fat_offset, data_offset, block_size;
  uint32_t blocks;
} SaveFilesystem;

// Walk the actual allocation chain, including extended contiguous nodes. The
// previous-node backlink and finite block budget reject cycles/overlap/repeats.
static bool chain_read(SaveFilesystem *fs,
                       uint32_t first,
                       size_t offset,
                       void *output,
                       size_t size) {
  if (first >= fs->blocks || offset > SYSTEM_SAVE_MAX ||
      size > SYSTEM_SAVE_MAX) {
    return false;
  }
  uint32_t node = first + 1, previous = 0;
  size_t position = 0, budget = fs->blocks;
  uint8_t *destination = output;
  while (node) {
    uint8_t entry[8];
    if (node > fs->blocks || !budget ||
        !verified_read(fs->metadata, 4, fs->fat_offset + node * 8, entry, 8)) {
      return false;
    }
    uint32_t back = le32(entry), next = le32(entry + 4);
    if (back != (previous ? previous : 0x80000000u)) {
      return false;
    }
    uint32_t end = node;
    if (next & 0x80000000u) {
      if (node == fs->blocks ||
          !verified_read(
              fs->metadata, 4, fs->fat_offset + (node + 1) * 8, entry, 8)) {
        return false;
      }
      end = le32(entry + 4) & 0x7fffffffu;
      if (end <= node || end > fs->blocks) {
        return false;
      }
    }
    if (end - node + 1 > budget) {
      return false;
    }
    budget -= end - node + 1;
    for (uint32_t index = node; index <= end; ++index) {
      if (offset < position + fs->block_size && size) {
        size_t within = offset > position ? offset - position : 0;
        size_t bytes = fs->block_size - within;
        if (bytes > size) {
          bytes = size;
        }
        if (!verified_read(
                fs->data,
                4,
                fs->data_offset + (index - 1) * fs->block_size + within,
                destination,
                bytes)) {
          return false;
        }
        offset += bytes;
        size -= bytes;
        destination += bytes;
      }
      position += fs->block_size;
      if (!size) {
        return true;
      }
    }
    previous = node;
    node = next & 0x7fffffffu;
  }
  return false;
}

typedef struct {
  bool internal;
  size_t offset, size;
  uint32_t first;
} SaveTable;
static bool table_read(SaveFilesystem *fs,
                       const SaveTable *table,
                       size_t offset,
                       void *output,
                       size_t size) {
  return range(table->size, offset, size) &&
         (table->internal
              ? chain_read(fs, table->first, offset, output, size)
              : verified_read(
                    fs->metadata, 4, table->offset + offset, output, size));
}
static bool extract_config(SavePartition partitions[2],
                           unsigned count,
                           uint8_t output[SYSTEM_CONFIG_SIZE]) {
  uint8_t header[0x88];
  if (!verified_read(&partitions[0], 4, 0, header, sizeof(header)) ||
      !magic(header, "SAVE", 0x40000) || le64(header + 8) != 0x20) {
    return false;
  }
  SaveFilesystem fs = {.metadata = &partitions[0],
                       .data = &partitions[count - 1],
                       .block_size = le32(header + 0x24),
                       .blocks = le32(header + 0x50)};
  if (fs.block_size < 512 || fs.block_size > 65536 ||
      (fs.block_size & (fs.block_size - 1)) || !fs.blocks ||
      fs.blocks > SYSTEM_SAVE_MAX / fs.block_size ||
      le32(header + 0x60) != fs.blocks ||
      !range(fs.metadata->levels[4].size,
             le64(header + 0x48),
             (fs.blocks + 1u) * 8u) ||
      !range(fs.data->levels[4].size,
             le64(header + 0x58),
             fs.blocks * fs.block_size)) {
    return false;
  }
  fs.fat_offset = (size_t)le64(header + 0x48);
  fs.data_offset = (size_t)le64(header + 0x58);
  SaveTable tables[2];
  for (unsigned i = 0; i < 2; ++i) {
    const uint8_t *entry = header + 0x68 + 16 * i;
    tables[i].internal = count == 1;
    tables[i].first = le32(entry);
    uint64_t size =
        count == 1 ? (uint64_t)le32(entry + 4) * fs.block_size
                   : ((uint64_t)le32(entry + 8) + (i ? 1 : 2)) * (i ? 48 : 40);
    if (!size || size > SYSTEM_SAVE_MAX ||
        (count == 2 &&
         !range(fs.metadata->levels[4].size, le64(entry), size))) {
      return false;
    }
    tables[i].size = (size_t)size;
    tables[i].offset = count == 2 ? (size_t)le64(entry) : 0;
  }
  // Root directory is entry 1. Follow its live file list; never search deleted
  // table entries for a coincidentally matching filename.
  uint8_t root[40], file[48];
  if (!table_read(&fs, &tables[0], 40, root, sizeof(root)) || le32(root) ||
      root[4]) {
    return false;
  }
  uint32_t index = le32(root + 28), found = 0;
  uint8_t selected[48];
  size_t budget = tables[1].size / 48;
  while (index) {
    if (!budget-- || index >= tables[1].size / 48 ||
        !table_read(&fs, &tables[1], (size_t)index * 48, file, sizeof(file)) ||
        le32(file) != 1) {
      return false;
    }
    if (!memcmp(file + 4, "config\0", 7)) {
      if (found++) {
        return false;
      }
      memcpy(selected, file, sizeof(file));
    }
    index = le32(file + 20);
  }
  if (!found) {
    partitions[0].error = SYSTEM_SAVE_NOT_FOUND;
    return false;
  }
  return le64(selected + 32) == SYSTEM_CONFIG_SIZE &&
         chain_read(&fs, le32(selected + 28), 0, output, SYSTEM_CONFIG_SIZE);
}

SystemSaveError system_save_config(const uint8_t *image,
                                   size_t image_size,
                                   uint8_t *workspace,
                                   size_t workspace_size,
                                   uint8_t output[SYSTEM_CONFIG_SIZE],
                                   bool (*cancel)(void)) {
  if (!output) {
    return SYSTEM_SAVE_FORMAT;
  }
  memset(output, 0, SYSTEM_CONFIG_SIZE);
  if (!image || image_size < 0x200 || image_size > SYSTEM_SAVE_MAX ||
      !workspace || workspace_size < image_size ||
      !magic(image + 0x100, "DISA", 0x40000)) {
    return SYSTEM_SAVE_FORMAT;
  }
  const uint8_t *header = image + 0x100;
  unsigned count = le32(header + 8), active = header[0x68];
  uint64_t table_offset = le64(header + (active ? 0x10 : 0x18));
  uint64_t table_size = le64(header + 0x20);
  uint8_t hash[32];
  if (!count || count > 2 || active > 1 || table_offset < 0x200 ||
      table_size > 0x10000 || !range(image_size, table_offset, table_size)) {
    return SYSTEM_SAVE_FORMAT;
  }
  if (!nwm_hash(image + table_offset, (size_t)table_size, hash) ||
      memcmp(hash, header + 0x6c, 32)) {
    return SYSTEM_SAVE_HASH;
  }
  SavePartition partitions[2] = {{.cancel = cancel}, {.cancel = cancel}};
  bool valid = true;
  for (unsigned i = 0; i < count; ++i) {
    uint64_t offset = le64(header + 0x28 + 16 * i);
    uint64_t size = le64(header + 0x30 + 16 * i);
    if (!range((size_t)table_size, offset, size) ||
        !partition_open(image,
                        image_size,
                        image + table_offset + offset,
                        (size_t)size,
                        le64(header + 0x48 + 16 * i),
                        le64(header + 0x50 + 16 * i),
                        &workspace,
                        &workspace_size,
                        &partitions[i])) {
      valid = false;
      break;
    }
  }
  if (valid && extract_config(partitions, count, output)) {
    return SYSTEM_SAVE_OK;
  }
  memset(output, 0, SYSTEM_CONFIG_SIZE);
  return partitions[0].error   ? partitions[0].error
         : partitions[1].error ? partitions[1].error
                               : SYSTEM_SAVE_FORMAT;
}
