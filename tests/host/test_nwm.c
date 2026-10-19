/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "nwm.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put32(uint8_t *p, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) {
    p[i] = (uint8_t)(value >> (8 * i));
  }
}
static void putbe(uint8_t *p, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) {
    p[3 - i] = (uint8_t)(value >> (8 * i));
  }
}
static void partitions(void) {
  uint8_t header[512] = {0}, mbr[512] = {0};
  memcpy(header + 0x100, "NCSD", 4);
  put32(header + 0x104, 6000);
  header[0x110] = 3;
  put32(header + 0x120, 1);
  put32(header + 0x124, 10);
  header[0x111] = 1;
  header[0x119] = 2;
  put32(header + 0x128, 11);
  put32(header + 0x12c, 5000);
  NwmPartition p;
  assert(nwm_partition(header, 6000, &p) == NWM_OK && p.keyslot == 4 &&
         p.sector == 11);
  header[0x119] = 3;
  assert(nwm_partition(header, 6000, &p) == NWM_OK && p.keyslot == 5);
  assert(nwm_partition(header, 5000, &p) == NWM_NCSD);
  header[0x108] = 1;
  assert(nwm_partition(header, 6000, &p) == NWM_NCSD);
  header[0x108] = 0;
  put32(header + 0x128, 10);
  assert(nwm_partition(header, 6000, &p) == NWM_NCSD);
  put32(header + 0x128, 11);
  put32(header + 0x12c, UINT32_MAX);
  assert(nwm_partition(header, UINT32_MAX, &p) == NWM_NCSD);
  p = (NwmPartition){11, 5000, 4};
  mbr[510] = 0x55;
  mbr[511] = 0xaa;
  mbr[450] = 6;
  put32(mbr + 454, 1);
  put32(mbr + 458, 4999);
  assert(nwm_fat_partition(mbr, &p) == NWM_OK && p.sector == 12 &&
         p.sectors == 4999);
  put32(mbr + 458, 5000);
  assert(nwm_fat_partition(mbr, &p) == NWM_MBR);
  put32(mbr + 458, 10);
  put32(mbr + 474, 1);
  assert(nwm_fat_partition(mbr, &p) == NWM_MBR);
}
static void zero_based_nand_partition(void) {
  // Synthetic NAND layout: leading TWL range includes sector zero, followed
  // by FIRM and CTRNAND. No real NAND header or console data is needed.
  uint8_t header[512] = {0};
  memcpy(header + 0x100, "NCSD", 4);
  put32(header + 0x104, 6000);
  header[0x110] = 1;
  header[0x118] = 1;
  put32(header + 0x120, 0);
  put32(header + 0x124, 100);
  header[0x111] = 3;
  header[0x119] = 2;
  put32(header + 0x128, 100);
  put32(header + 0x12c, 20);
  header[0x112] = 1;
  header[0x11a] = 2;
  put32(header + 0x130, 120);
  put32(header + 0x134, 5000);
  NwmPartition partition;
  assert(nwm_partition(header, 6000, &partition) == NWM_OK);
  assert(partition.sector == 120 && partition.sectors == 5000 &&
         partition.keyslot == 4);
  header[0x11a] = 3;
  assert(nwm_partition(header, 6000, &partition) == NWM_OK &&
         partition.keyslot == 5);
  // Allowing zero does not relax overlap, physical bounds or declared bounds.
  put32(header + 0x128, 99);
  assert(nwm_partition(header, 6000, &partition) == NWM_NCSD);
  put32(header + 0x128, 100);
  put32(header + 0x130, 119);
  assert(nwm_partition(header, 6000, &partition) == NWM_NCSD);
  put32(header + 0x130, 120);
  assert(nwm_partition(header, 5119, &partition) == NWM_NCSD);
  put32(header + 0x104, 5119);
  assert(nwm_partition(header, 6000, &partition) == NWM_NCSD);
}

static void counters(void) {
  // Feed a synthetic TMIO response through libn3ds's R2 normalization, then
  // check the loader hashes the original bytes, not the normalized words.
  uint32_t raw[4] = {0x12345678, 0xabcdef01, 0x23456789, 0x00abcdef}, cid[4];
  cid[0] = raw[3] << 8 | raw[2] >> 24;
  cid[1] = raw[2] << 8 | raw[1] >> 24;
  cid[2] = raw[1] << 8 | raw[0] >> 24;
  cid[3] = raw[0] << 8;
  uint8_t bytes[16], expected[32], counter[16];
  for (unsigned i = 0; i < 4; ++i) {
    put32(bytes + 4 * i, raw[i]);
  }
  assert(nwm_hash(bytes, 16, expected));
  nwm_cid_counter(cid, counter);
  assert(!memcmp(expected, counter, 16));
  memset(counter, 255, 16);
  nwm_add_counter(counter, 1);
  for (unsigned i = 0; i < 16; ++i) {
    assert(counter[i] == 0);
  }
  nwm_add_counter(counter, 0x12345678);
  assert(counter[12] == 0x12 && counter[15] == 0x78);
  uint8_t header[512] = {0};
  for (unsigned i = 0; i < 8; ++i) {
    header[0x108 + i] = (uint8_t)(i + 1);
  }
  nwm_ncch_counter(header, 2, counter);
  assert(counter[0] == 8 && counter[7] == 1 && counter[8] == 2);
  header[0x112] = 1;
  put32(header + 0x1a0, 5);
  nwm_ncch_counter(header, 2, counter);
  assert(counter[0] == 1 && counter[7] == 8 && counter[14] == 10 &&
         counter[15] == 0);
}
static void tmd_hashes(uint8_t *data) {
  nwm_hash(data + 0xb04, 96, data + 0x208);
  nwm_hash(data + 0x204, 0x900, data + 0x1e4);
}
static void metadata(void) {
  uint8_t tmd[0xb04 + 96] = {0};
  NwmContent content;
  putbe(tmd, 0x10004);
  putbe(tmd + 0x18c, 0x00040130);
  putbe(tmd + 0x190, 0x2d02);
  tmd[0x1dc] = 44;
  tmd[0x1df] = 2;
  tmd[0x1e1] = 1;
  tmd[0x207] = 2;
  putbe(tmd + 0xb04, 123);
  putbe(tmd + 0xb04 + 12, 0xc00);
  putbe(tmd + 0xb34, 456);
  tmd[0xb34 + 5] = 1;
  putbe(tmd + 0xb34 + 12, 0x1000);
  memset(tmd + 0xb34 + 16, 0x5a, 32);
  tmd_hashes(tmd);
  assert(nwm_tmd(tmd, sizeof(tmd), &content) == NWM_OK);
  assert(content.content_id == 456 && content.size == 0x1000 &&
         content.title_version == 11264 && content.content_hash[0] == 0x5a);
  for (size_t n = 0; n < sizeof(tmd); n += 13) {
    assert(nwm_tmd(tmd, n, &content) == NWM_TMD);
  }
  tmd[0xb34 + 16] ^= 1;
  assert(nwm_tmd(tmd, sizeof(tmd), &content) == NWM_TMD);
  tmd_hashes(tmd);
  tmd[0x1e1] = 2;
  assert(nwm_tmd(tmd, sizeof(tmd), &content) == NWM_TMD);
  tmd[0x1e1] = 1;
  tmd[0xb34 + 5] = 0;
  tmd_hashes(tmd);
  assert(nwm_tmd(tmd, sizeof(tmd), &content) == NWM_TMD);
}
static void module_hashes(uint8_t *module) {
  nwm_hash(module + 0x200, 0x400, module + 0x160);
  nwm_hash(module + 0xc00, 32, module + 0xa00 + 0x1e0);
  nwm_hash(module + 0xa00, 512, module + 0x1c0);
}
static void modules(void) {
  uint8_t module[0xe00] = {0};
  NwmLayout layout;
  const uint8_t *code;
  size_t size;
  bool compressed;
  memcpy(module + 0x100, "NCCH", 4);
  put32(module + 0x104, 7);
  put32(module + 0x118, 0x2d02);
  put32(module + 0x11c, 0x00040130);
  put32(module + 0x180, 0x400);
  module[0x18f] = 4;
  put32(module + 0x1a0, 5);
  put32(module + 0x1a4, 2);
  put32(module + 0x1a8, 1);
  put32(module + 0x210, 0x100000);
  memcpy(module + 0x400, module + 0x118, 8);
  memcpy(module + 0xa00, ".code", 5);
  put32(module + 0xa0c, 32);
  memset(module + 0xc00, 0x51, 32);
  module_hashes(module);
  assert(nwm_ncch(module, sizeof(module), &layout) == NWM_OK &&
         !layout.encrypted);
  assert(nwm_code(module, sizeof(module), &layout, &code, &size, &compressed) ==
             NWM_OK &&
         code == module + 0xc00 && size == 32 && !compressed);
  module[0x18f] = 0;
  assert(nwm_ncch(module, sizeof(module), &layout) == NWM_OK &&
         layout.encrypted);
  module[0x18b] = 1;
  assert(nwm_ncch(module, sizeof(module), &layout) == NWM_CRYPTO);
  module[0x18b] = 0;
  module[0x18f] = 0x20;
  assert(nwm_ncch(module, sizeof(module), &layout) == NWM_CRYPTO);
  module[0x18f] = 4;
  for (size_t n = 0; n < sizeof(module); n += 511) {
    assert(nwm_ncch(module, n, &layout) != NWM_OK);
  }
  assert(nwm_ncch(module, sizeof(module), &layout) == NWM_OK);
  module[0x200] ^= 1;
  assert(nwm_code(module, sizeof(module), &layout, &code, &size, &compressed) ==
         NWM_EXHEADER);
  module[0x200] ^= 1;
  module[0xa10] = 1;
  assert(nwm_code(module, sizeof(module), &layout, &code, &size, &compressed) ==
         NWM_EXEFS);
  module[0xa10] = 0;
  module[0xc00] ^= 1;
  assert(nwm_code(module, sizeof(module), &layout, &code, &size, &compressed) ==
         NWM_CODE_HASH);
  module[0xc00] ^= 1;
  memcpy(module + 0xa10, "other", 5);
  put32(module + 0xa18, 16);
  put32(module + 0xa1c, 32);
  module_hashes(module);
  assert(nwm_code(module, sizeof(module), &layout, &code, &size, &compressed) ==
         NWM_EXEFS);
}
static bool cancelled(void) {
  return true;
}
static void pool_and_compression(void) {
  uint8_t code[512] = {0};
  uint32_t starts[4], sizes[4];
  put32(code, 0x524c00);
  put32(code + 4, 0x3ed);
  put32(code + 0x28, 0x53fe18);
  put32(code + 0x34, 0x527000);
  const unsigned slots[] = {0x20, 0x10, 0x2c, 0x38};
  for (unsigned i = 0; i < 4; ++i) {
    put32(code + slots[i], 0x100000 + 128 + i * 64 + 16);
    put32(code + slots[i] + 4, 0x100000 + 128 + i * 64);
  }
  // Other types may be invalid or different: selection is exclusively type 4.
  put32(code + 8, 0xffffffff);
  put32(code + 12, 0xfffffffe);
  assert(nwm_pool(code, sizeof(code), starts, sizes, NULL) == NWM_OK &&
         starts[1] == 192 && sizes[1] == 16);
  assert(nwm_pool(code, sizeof(code), starts, sizes, cancelled) ==
         NWM_CANCELLED);
  memcpy(code + 384, code, 64);
  assert(nwm_pool(code, sizeof(code), starts, sizes, NULL) == NWM_AMBIGUOUS);
  memset(code + 384, 0, 64);
  put32(code + 0x14, 0x100000 + 128);
  assert(nwm_pool(code, sizeof(code), starts, sizes, NULL) == NWM_BLOBS);
  uint8_t packed[32] = {0, 0xf0, 65, 66, 67, 0x10};
  size_t output;
  put32(packed + 6, 14 | (8u << 24));
  put32(packed + 10, 7);
  assert(nwm_unpack(packed, 14, sizeof(packed), &output) == NWM_OK &&
         output == 21);
  assert(!memcmp(packed, "ABCABCABCABCABCABCABC", 21));
  memset(packed, 0xff, sizeof(packed));
  assert(nwm_unpack(packed, 14, sizeof(packed), &output) == NWM_COMPRESSION);
  uint32_t seed = 0x1234abcd;
  for (unsigned i = 0; i < 20000; ++i) {
    for (unsigned j = 0; j < sizeof(code); ++j) {
      seed = seed * 1664525 + 1013904223;
      code[j] = (uint8_t)(seed >> 24);
    }
    NwmPartition p;
    NwmLayout layout;
    NwmContent content;
    (void)nwm_partition(code, 0x200000, &p);
    (void)nwm_ncch(code, 0x1000, &layout);
    (void)nwm_tmd(code, sizeof(code), &content);
    (void)nwm_pool(code, sizeof(code), starts, sizes, NULL);
    (void)nwm_unpack(code, (i % 500) + 8, sizeof(code), &output);
  }
}
static void key_database_tests(void) {
  uint8_t records[32 * 4] = {0};
  const uint8_t *selected[7];
  records[0] = 4;
  records[1] = 'N';
  records[14] = 2;
  records[32] = 0x2c;
  records[33] = 'X';
  records[64] = 5;
  records[65] = 'Y';
  records[78] = 1;  // Other unit family.
  records[96] = 0x18;
  records[97] = 'X';
  records[111] = 1;  // Unused encrypted key.
  assert(nwm_keydb(records, sizeof(records), 2, selected) == NWM_OK);
  assert(selected[2] == records + 16 && selected[6] == records + 48 &&
         !selected[4]);
  assert(nwm_keydb(records, sizeof(records), 1, selected) == NWM_OK);
  assert(!selected[2] && selected[4] == records + 80);
  records[15] = 1;
  assert(nwm_keydb(records, sizeof(records), 2, selected) ==
         NWM_KEYDB_ENCRYPTED);
  for (unsigned i = 0; i < 7; ++i) {
    assert(!selected[i]);
  }
  records[15] = 0;
  records[32] = 4;
  records[33] = 'N';
  assert(nwm_keydb(records, sizeof(records), 2, selected) == NWM_AMBIGUOUS);
  records[34] = 'n';  // Named key is not the default slot key.
  assert(nwm_keydb(records, sizeof(records), 2, selected) == NWM_OK);
  records[96] = 64;
  assert(nwm_keydb(records, sizeof(records), 2, selected) == NWM_KEYDB);
  assert(nwm_keydb(records, sizeof(records) - 1, 2, selected) == NWM_KEYDB);
  assert(nwm_keydb(records, 0, 2, selected) == NWM_KEYDB);
  assert(nwm_keydb(records, NWM_KEYDB_MAX + 32, 2, selected) == NWM_KEYDB);
}

int main(void) {
  key_database_tests();
  partitions();
  zero_based_nand_partition();
  counters();
  metadata();
  modules();
  pool_and_compression();
  puts(
      "NWM: NCSD/MBR/CID counters, TMD content selection/hashes, "
      "NCCH/ExeFS/code integrity, type-4 pool, BLZ bounds/cancellation and "
      "20000 malformed inputs PASS");
}
