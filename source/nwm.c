/* SPDX-License-Identifier: GPL-3.0-or-later */
// Format/decryption-counter references: GodMode9 f3b9ec7 (nand.c, ncch.c,
// tmd.c, codelzss.c). See docs/FIRMWARE.md for provenance and trust
// limitations.
#include "nwm.h"
#include "tinycrypt/sha256.h"
#include <limits.h>
#include <string.h>

static uint32_t le32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}
static uint32_t be32(const uint8_t *p) {
  return (uint32_t)p[3] | (uint32_t)p[2] << 8 | (uint32_t)p[1] << 16 |
         (uint32_t)p[0] << 24;
}
static unsigned be16(const uint8_t *p) {
  return (unsigned)p[0] << 8 | p[1];
}
static bool span(size_t total, size_t start, size_t length) {
  return start <= total && length <= total - start;
}
static bool hash_matches(const void *data,
                         size_t size,
                         const uint8_t *expected) {
  uint8_t hash[32];
  return nwm_hash(data, size, hash) && !memcmp(hash, expected, 32);
}
bool nwm_hash(const void *data, size_t size, uint8_t hash[32]) {
  struct tc_sha256_state_struct state;
  return data && hash && size <= UINT_MAX && tc_sha256_init(&state) &&
         tc_sha256_update(&state, data, (unsigned)size) &&
         tc_sha256_final(hash, &state);
}
void nwm_add_counter(uint8_t counter[16], uint32_t blocks) {
  for (unsigned i = 16; i && blocks;) {
    --i;
    unsigned sum = counter[i] + (blocks & 255u);
    counter[i] = (uint8_t)sum;
    blocks = (blocks >> 8) + (sum >> 8);
  }
}
void nwm_cid_counter(const uint32_t cid[4], uint8_t counter[16]) {
  // libn3ds normalizes R2 words; GM9 hashes the original TMIO response bytes.
  // The response's unused high byte is zero. Reverse the libn3ds shift/order.
  uint8_t raw[16], hash[32];
  for (unsigned i = 0; i < 4; ++i) {
    uint32_t word = cid[3 - i] >> 8;
    if (i < 3) {
      word |= cid[2 - i] << 24;
    }
    for (unsigned j = 0; j < 4; ++j) {
      raw[i * 4 + j] = (uint8_t)(word >> (8 * j));
    }
  }
  nwm_hash(raw, sizeof(raw), hash);
  memcpy(counter, hash, 16);
}
NwmError nwm_partition(const uint8_t header[512],
                       uint32_t sectors,
                       NwmPartition *out) {
  if (!header || !out) {
    return NWM_ARGUMENT;
  }
  if (memcmp(header + 0x100, "NCSD", 4) || le32(header + 0x108) ||
      le32(header + 0x10c)) {
    return NWM_NCSD;
  }
  // NAND's leading TWL partition may begin at sector zero. Match GodMode9's
  // ValidateNandNcsdHeader: only preceding partition extents constrain the
  // next start; the NCSD header is not a separately reserved partition here.
  uint32_t previous = 0, declared = le32(header + 0x104);
  unsigned found = 0;
  for (unsigned i = 0; i < 8; ++i) {
    uint32_t start = le32(header + 0x120 + 8 * i),
             count = le32(header + 0x124 + 8 * i);
    if (!count) {
      continue;
    }
    if (!header[0x110 + i] || start < previous ||
        !span(sectors, start, count) || !span(declared, start, count)) {
      return NWM_NCSD;
    }
    previous = start + count;
    unsigned crypto = header[0x118 + i];
    if (header[0x110 + i] == 1 && (crypto == 2 || crypto == 3)) {
      *out = (NwmPartition){start, count, (uint8_t)(crypto == 2 ? 4 : 5)};
      ++found;
    }
  }
  return found == 1 ? NWM_OK : NWM_NCSD;
}
NwmError nwm_fat_partition(const uint8_t mbr[512], NwmPartition *partition) {
  if (!mbr || !partition) {
    return NWM_ARGUMENT;
  }
  if (mbr[510] != 0x55 || mbr[511] != 0xaa) {
    return NWM_MBR;
  }
  const uint8_t *entry = mbr + 446;
  uint32_t start = le32(entry + 8), count = le32(entry + 12);
  if (!start || !count || !span(partition->sectors, start, count)) {
    return NWM_MBR;
  }
  if (entry[4] != 4 && entry[4] != 6 && entry[4] != 0xe && entry[4] != 0xb &&
      entry[4] != 0xc) {
    return NWM_MBR;
  }
  for (unsigned i = 1; i < 4; ++i) {
    if (le32(entry + 16 * i + 12)) {
      return NWM_MBR;
    }
  }
  partition->sector += start;
  partition->sectors = count;
  return NWM_OK;
}
NwmError nwm_tmd(const uint8_t *data, size_t size, NwmContent *content) {
  static const uint8_t title[8] = {0, 4, 1, 0x30, 0, 0, 0x2d, 2};
  if (!data || !content) {
    return NWM_ARGUMENT;
  }
  if (size < 0xb04 || size > NWM_TMD_MAX || be32(data) != 0x10004 ||
      memcmp(data + 0x18c, title, 8)) {
    return NWM_TMD;
  }
  unsigned count = be16(data + 0x1de), boot = be16(data + 0x1e0), covered = 0;
  if (!count || count > 64 || size != 0xb04 + 48 * count ||
      !hash_matches(data + 0x204, 0x900, data + 0x1e4)) {
    return NWM_TMD;
  }
  for (unsigned i = 0; i < 64 && covered < count; ++i) {
    const uint8_t *info = data + 0x204 + 36 * i;
    unsigned n = be16(info + 2);
    if (!n) {
      continue;
    }
    if (be16(info) != covered || n > count - covered ||
        !hash_matches(data + 0xb04 + 48 * covered, 48 * n, info + 4)) {
      return NWM_TMD;
    }
    covered += n;
  }
  if (covered != count) {
    return NWM_TMD;
  }
  memset(content, 0, sizeof(*content));
  bool found = false;
  for (unsigned i = 0; i < count; ++i) {
    const uint8_t *record = data + 0xb04 + 48 * i;
    for (unsigned j = 0; j < i; ++j) {
      const uint8_t *other = data + 0xb04 + 48 * j;
      if (be32(record) == be32(other) || be16(record + 4) == be16(other + 4)) {
        return NWM_TMD;
      }
    }
    if (be16(record + 4) != boot) {
      continue;
    }
    uint32_t length = be32(record + 12);
    if (be32(record + 8) || length < 0xa00 || length > NWM_MODULE_MAX) {
      return NWM_TMD;
    }
    content->content_id = be32(record);
    content->size = length;
    content->title_version = be16(data + 0x1dc);
    memcpy(content->content_hash, record + 16, 32);
    found = true;
  }
  return found ? NWM_OK : NWM_TMD;
}
NwmError nwm_ncch(const uint8_t header[512], size_t size, NwmLayout *layout) {
  static const uint8_t title[8] = {2, 0x2d, 0, 0, 0x30, 1, 4, 0};
  if (!header || !layout) {
    return NWM_ARGUMENT;
  }
  if (size < 0xa00 || size > NWM_MODULE_MAX ||
      memcmp(header + 0x100, "NCCH", 4) || memcmp(header + 0x118, title, 8) ||
      le32(header + 0x104) != (size / 512) || size % 512 ||
      le32(header + 0x180) != 0x400 || header[0x113] || header[0x112] > 2 ||
      header[0x18e]) {
    return NWM_NCCH;
  }
  uint32_t off = le32(header + 0x1a0), units = le32(header + 0x1a4),
           hash = le32(header + 0x1a8);
  if (off < 5 || !units || !hash || hash > units ||
      !span(size / 512, off, units)) {
    return NWM_NCCH;
  }
  // Validate the other declared regions too; nothing may overlap
  // ExeFS/exheader.
  uint32_t plain = le32(header + 0x190), plain_size = le32(header + 0x194);
  uint32_t rom = le32(header + 0x1b0), rom_size = le32(header + 0x1b4);
  if (plain_size && (plain < 5 || !span(off, plain, plain_size))) {
    return NWM_NCCH;
  }
  if (rom_size && (rom < off + units || !span(size / 512, rom, rom_size))) {
    return NWM_NCCH;
  }
  layout->exefs_offset = off * 512;
  layout->exefs_size = units * 512;
  layout->exefs_hash_size = hash * 512;
  layout->encrypted = !(header[0x18f] & 4);
  if (layout->encrypted && (header[0x18b] || (header[0x18f] & 0x21))) {
    return NWM_CRYPTO;
  }
  return NWM_OK;
}
void nwm_ncch_counter(const uint8_t header[512],
                      unsigned section,
                      uint8_t counter[16]) {
  memset(counter, 0, 16);
  if (header[0x112] == 1) {
    memcpy(counter, header + 0x108, 8);
    nwm_add_counter(counter, section == 1 ? 0x200 : le32(header + 0x1a0) * 512);
  } else {
    for (unsigned i = 0; i < 8; ++i) {
      counter[i] = header[0x10f - i];
    }
    counter[8] = (uint8_t)section;
  }
}
NwmError nwm_code(const uint8_t *module,
                  size_t size,
                  const NwmLayout *layout,
                  const uint8_t **code,
                  size_t *code_size,
                  bool *compressed) {
  if (!module || !layout || !code || !code_size || !compressed ||
      size < 0x600 || !span(size, layout->exefs_offset, layout->exefs_size) ||
      layout->exefs_size < 512 ||
      layout->exefs_hash_size > layout->exefs_size) {
    return NWM_ARGUMENT;
  }
  if (!hash_matches(module + 0x200, 0x400, module + 0x160) ||
      le32(module + 0x210) != 0x100000 ||
      memcmp(module + 0x400, module + 0x118, 8)) {
    return NWM_EXHEADER;
  }
  const uint8_t *exefs = module + layout->exefs_offset;
  if (!hash_matches(exefs, layout->exefs_hash_size, module + 0x1c0)) {
    return NWM_EXEFS;
  }
  unsigned found = 0;
  for (unsigned i = 0; i < 10; ++i) {
    const uint8_t *entry = exefs + 16 * i;
    if (!entry[0]) {
      continue;
    }
    uint32_t offset = le32(entry + 8), length = le32(entry + 12);
    if (!length || !span(layout->exefs_size - 512, offset, length)) {
      return NWM_EXEFS;
    }
    for (unsigned j = 0; j < i; ++j) {
      const uint8_t *other = exefs + 16 * j;
      if (!other[0]) {
        continue;
      }
      uint32_t start = le32(other + 8), n = le32(other + 12);
      if (offset < start + n && start < offset + length) {
        return NWM_EXEFS;
      }
    }
    if (memcmp(entry, ".code\0\0\0", 8)) {
      continue;
    }
    if (++found != 1 || length > NWM_CODE_MAX) {
      return NWM_EXEFS;
    }
    *code = exefs + 512 + offset;
    *code_size = length;
    if (!hash_matches(*code, length, exefs + 0x1e0 - 32 * i)) {
      return NWM_CODE_HASH;
    }
  }
  *compressed = (module[0x20d] & 1) != 0;
  return found == 1 ? NWM_OK : NWM_EXEFS;
}
NwmError nwm_unpack(uint8_t *buffer,
                    size_t input_size,
                    size_t capacity,
                    size_t *output_size) {
  if (!buffer || !output_size || input_size < 8 || input_size > capacity ||
      capacity > NWM_CODE_MAX) {
    return NWM_COMPRESSION;
  }
  uint32_t footer = le32(buffer + input_size - 8),
           extra = le32(buffer + input_size - 4);
  size_t packed = footer & 0xffffff, header = footer >> 24;
  if (header < 8 || header > packed || packed > input_size || !extra ||
      extra > capacity - input_size) {
    return NWM_COMPRESSION;
  }
  size_t start = input_size - packed, input = input_size - header,
         end = input_size + extra, output = end;
  while (input > start && output > start) {
    if (output < input) {
      return NWM_COMPRESSION;
    }
    unsigned flags = buffer[--input];
    for (unsigned bit = 0; bit < 8 && input > start && output > start; ++bit) {
      if (flags & (128u >> bit)) {
        if (input - start < 2) {
          return NWM_COMPRESSION;
        }
        input -= 2;
        unsigned value = buffer[input] | (unsigned)buffer[input + 1] << 8;
        unsigned count = (value >> 12) + 3, offset = (value & 4095) + 2;
        if (count > output - start || offset >= end - output ||
            output - count < input) {
          return NWM_COMPRESSION;
        }
        while (count--) {
          uint8_t byte = buffer[output + offset];
          buffer[--output] = byte;
        }
      } else {
        if (output < input) {
          return NWM_COMPRESSION;
        }
        buffer[--output] = buffer[--input];
      }
    }
  }
  if (input != start || output != start) {
    return NWM_COMPRESSION;
  }
  *output_size = end;
  return NWM_OK;
}
const char *nwm_error_name(uint32_t error) {
  static const char *const names[] = {"ARGUMENT",
                                      "DEVICE",
                                      "NCSD",
                                      "MBR/KEYS",
                                      "AES TIMEOUT",
                                      "FILESYSTEM",
                                      "NWM MISSING",
                                      "AMBIGUOUS NWM",
                                      "TMD",
                                      "CONTENT HASH",
                                      "NCCH",
                                      "UNSUPPORTED CRYPTO",
                                      "EXHEADER HASH",
                                      "EXEFS",
                                      "CODE HASH",
                                      "COMPRESSION",
                                      "BLOB LOCATIONS",
                                      "MEMORY",
                                      "CANCELLED",
                                      "READ",
                                      "DEADLINE",
                                      "KEY DATABASE",
                                      "ENCRYPTED KEY DATABASE"};
  return error == 0 ? "OK"
         : error >= NWM_ARGUMENT && error <= NWM_KEYDB_ENCRYPTED
             ? names[error - NWM_ARGUMENT]
             : "STORAGE";
}

NwmError nwm_pool(const uint8_t *code,
                  size_t size,
                  uint32_t starts[4],
                  uint32_t sizes[4],
                  bool (*cancel)(void)) {
  // GBATEK's newer NWM literal pool, also observed by the operator in all 194
  // supplied release analyses. The older layout has no evidence and is
  // rejected. Unused type-1/type-5 slots are deliberately not selected or
  // interpreted.
  static const unsigned slots[4] = {0x20, 0x10, 0x2c, 0x38};
  if (!code || !starts || !sizes || size < 0x40 || size > NWM_CODE_MAX) {
    return NWM_BLOBS;
  }
  bool found = false;
  for (size_t offset = 0; offset <= size - 0x40; offset += 4) {
    if (!(offset & 4095) && cancel && cancel()) {
      return NWM_CANCELLED;
    }
    if (le32(code + offset) != 0x524c00 || le32(code + offset + 4) != 0x3ed ||
        le32(code + offset + 0x28) != 0x53fe18 ||
        le32(code + offset + 0x34) != 0x527000) {
      continue;
    }
    if (found) {
      return NWM_AMBIGUOUS;
    }
    for (unsigned i = 0; i < 4; ++i) {
      uint32_t end = le32(code + offset + slots[i]),
               start = le32(code + offset + slots[i] + 4);
      if (start < 0x100000 || end <= start || end - 0x100000 > size) {
        return NWM_BLOBS;
      }
      starts[i] = start - 0x100000;
      sizes[i] = end - start;
      if (starts[i] < offset + 0x40 && offset < starts[i] + sizes[i]) {
        return NWM_BLOBS;
      }
      for (unsigned j = 0; j < i; ++j) {
        if (starts[i] < starts[j] + sizes[j] &&
            starts[j] < starts[i] + sizes[i]) {
          return NWM_BLOBS;
        }
      }
    }
    found = true;
  }
  return found ? NWM_OK : NWM_BLOBS;
}
