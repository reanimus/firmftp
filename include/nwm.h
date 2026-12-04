/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Internal read-only NWM loader. No NAND filenames, writes or other titles are
// exposed through its IPC interface. The fixed system config save is also
// readable, along with the two fixed LCD calibration files. All offsets are
// bytes unless named sectors. GodMode9 BuildKeyDb writes an unencrypted
// database here.
#define NWM_KEYS_DEFAULT "sd:/gm9/out/aeskeydb.bin"
enum {
  NWM_KEYS_PATH_MAX = 112,
  NWM_KEYDB_MAX = 16384,
  NWM_MODULE_MAX = 16 * 1024 * 1024,
  NWM_CODE_MAX = 8 * 1024 * 1024,
  NWM_IO_MAX = 16384,
  NWM_TMD_MAX = 0xb04 + 64 * 48,
  NWM_OPEN = 1,
  NWM_READ,
  NWM_CRYPT,
  NWM_CLOSE,
  NWM_OPEN_CONFIG,
  NWM_OPEN_CAL0,
  NWM_OPEN_CAL1
};
typedef enum {
  NWM_OK = 0,
  NWM_ARGUMENT = 300,
  NWM_DEVICE,
  NWM_NCSD,
  NWM_MBR,
  NWM_AES_TIMEOUT,
  NWM_FILESYSTEM,
  NWM_NOT_FOUND,
  NWM_AMBIGUOUS,
  NWM_TMD,
  NWM_CONTENT_HASH,
  NWM_NCCH,
  NWM_CRYPTO,
  NWM_EXHEADER,
  NWM_EXEFS,
  NWM_CODE_HASH,
  NWM_COMPRESSION,
  NWM_BLOBS,
  NWM_MEMORY,
  NWM_CANCELLED,
  NWM_IO,
  NWM_DEADLINE,
  NWM_KEYDB,
  NWM_KEYDB_ENCRYPTED
} NwmError;

typedef struct {
  uint32_t sector, sectors;
  uint8_t keyslot;
} NwmPartition;

// One cache-line-rounded IPC result, all bytes written by ARM9 on OPEN.
typedef struct {
  uint32_t content_id, size, title_version;
  uint8_t content_hash[32];
  uint32_t keys_loaded;
  uint8_t reserved[16];
} NwmContent;

typedef struct {
  uint32_t exefs_offset, exefs_size, exefs_hash_size;
  bool encrypted;
} NwmLayout;

bool nwm_hash(const void *data, size_t size, uint8_t hash[32]);
void nwm_add_counter(uint8_t counter[16], uint32_t blocks);
void nwm_cid_counter(const uint32_t cid[4], uint8_t counter[16]);
NwmError nwm_partition(const uint8_t header[512],
                       uint32_t sectors,
                       NwmPartition *out);
NwmError nwm_fat_partition(const uint8_t mbr[512], NwmPartition *partition);
NwmError nwm_tmd(const uint8_t *data, size_t size, NwmContent *content);
NwmError nwm_ncch(const uint8_t header[512], size_t size, NwmLayout *layout);
void nwm_ncch_counter(const uint8_t header[512],
                      unsigned section,
                      uint8_t counter[16]);
NwmError nwm_code(const uint8_t *module,
                  size_t size,
                  const NwmLayout *layout,
                  const uint8_t **code,
                  size_t *code_size,
                  bool *compressed);
// In-place backwards LZSS. Capacity is an allocated bound, never a header
// claim.
NwmError nwm_unpack(uint8_t *buffer,
                    size_t input_size,
                    size_t capacity,
                    size_t *output_size);
NwmError nwm_pool(const uint8_t *code,
                  size_t size,
                  uint32_t starts[4],
                  uint32_t sizes[4],
                  bool (*cancel)(void));
const char *nwm_error_name(uint32_t error);

// Absolute SD-only ASCII filename, no relative or ambiguous FAT components.
bool nwm_key_path_valid(const char *path, size_t length);
// Validate all records before publishing borrowed key pointers. Unit is GM9's
// 1=development, 2=retail. Missing keys retain boot-initialized slot contents.
NwmError nwm_keydb(const uint8_t *data,
                   size_t size,
                   unsigned unit,
                   const uint8_t *selected[7]);

// ARM11 application-context IPC helper. Caller drains/pauses logging first.
// Cancellation drains the outstanding command before buffers may be freed.
uint32_t nwm_request_native(const void *input,
                            uint32_t input_size,
                            void *output,
                            uint32_t output_size,
                            unsigned operation,
                            uint32_t offset,
                            unsigned section,
                            bool (*cancel)(void));
