/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ipc_validate.h"
#include "ipc_handler.h"
#include "fs.h"
#include "nwm.h"
#include <string.h>

// AXI RAM used by ARM11 and the 128 MiB FCRAM common to supported models.
// Exclude ARM9 RAM/TCM, MMIO, VRAM, DSP banks and unmapped/overflowing ranges.
// Both endpoints are cache-line aligned, so range rounding remains inside RAM.
static bool shared_range(uint32_t address, uint32_t bytes) {
  uint32_t end = address >= 0x20000000u ? 0x28000000u : 0x20000000u;
  return address >= 0x1ff80000u && address < end && bytes <= end - address;
}

static unsigned path_count(uint32_t command) {
  switch (command) {
    case IPC_CMD9_FREPLACE:
      return 3;
    case IPC_CMD9_FRENAME:
      return 2;
    case IPC_CMD9_FOPEN:
    case IPC_CMD9_FSTAT:
    case IPC_CMD9_FCHDIR:
    case IPC_CMD9_FOPEN_DIR:
    case IPC_CMD9_FMKDIR:
    case IPC_CMD9_FUNLINK:
    case IPC_CMD9_FREMOVE:
    case IPC_CMD9_FUPLOAD_OPEN:
    case IPC_CMD9_FUTIME:
      return 1;
    default:
      return 0;
  }
}

// Covers the native adapter's full root+FTP-path buffer, with a fixed upper
// bound even for callers outside FTP. NWM key paths have their own smaller cap.
enum {
  kPathCapacity = 2048
};

static bool output_fits(const uint32_t *buffer,
                        uint32_t bytes,
                        uint32_t alignment) {
  return buffer[1] >= bytes && !(buffer[0] & (alignment - 1));
}

bool firmftp_ipc_valid(uint32_t command, const uint32_t *arguments) {
  // Match the complete code, including descriptor and scalar-parameter counts.
  // Unsupported legacy-mode calls and high/response bits are never dispatched.
  switch (command) {
    case IPC_CMD9_FMOUNT:
    case IPC_CMD9_FUNMOUNT:
    case IPC_CMD9_FGETFREE:
    case IPC_CMD9_FOPEN:
    case IPC_CMD9_FREAD:
    case IPC_CMD9_FWRITE:
    case IPC_CMD9_FSYNC:
    case IPC_CMD9_FLSEEK:
    case IPC_CMD9_FTELL:
    case IPC_CMD9_FSIZE:
    case IPC_CMD9_FCLOSE:
    case IPC_CMD9_FSTAT:
    case IPC_CMD9_FCHDIR:
    case IPC_CMD9_FOPEN_DIR:
    case IPC_CMD9_FREAD_DIR:
    case IPC_CMD9_FCLOSE_DIR:
    case IPC_CMD9_FMKDIR:
    case IPC_CMD9_FRENAME:
    case IPC_CMD9_FUNLINK:
    case IPC_CMD9_FREMOVE:
    case IPC_CMD9_FREPLACE:
    case IPC_CMD9_FUPLOAD_OPEN:
    case IPC_CMD9_FTRUNCATE:
    case IPC_CMD9_FUTIME:
    case IPC_CMD9_FCLOCK:
    case IPC_CMD9_NWM:
    case IPC_CMD9_PRNG_GET_SEED:
    case IPC_CMD9_PRNG_GET_RAND0:
    case IPC_CMD9_PRNG_GET_RAND1:
    case IPC_CMD9_PREPARE_POWER:
      break;
    default:
      return false;
  }
  if (!arguments && command != IPC_CMD9_PREPARE_POWER) {
    return false;
  }
  unsigned buffers =
      IPC_CMD_SEND_BUFS_MASK(command) + IPC_CMD_RECV_BUFS_MASK(command);
  for (unsigned i = 0; i < buffers; ++i) {
    uint32_t address = arguments[2 * i], bytes = arguments[2 * i + 1];
    if (!(address == 0 && bytes == 0) && !shared_range(address, bytes)) {
      return false;
    }
  }
  for (unsigned i = 0; i < path_count(command); ++i) {
    uint32_t bytes = arguments[2 * i + 1];
    if (!bytes || bytes > kPathCapacity) {
      return false;
    }
  }
  switch (command) {
    case IPC_CMD9_FGETFREE:
      return arguments[2] < FS_MAX_DRIVES &&
             output_fits(arguments, sizeof(u64), 8);
    case IPC_CMD9_FMOUNT:
    case IPC_CMD9_FUNMOUNT:
      return arguments[0] < FS_MAX_DRIVES;
    case IPC_CMD9_FOPEN:
    case IPC_CMD9_FOPEN_DIR:
    case IPC_CMD9_FUPLOAD_OPEN:
    case IPC_CMD9_FREAD:
    case IPC_CMD9_FWRITE:
      return output_fits(arguments + 2, sizeof(u32), 4);
    case IPC_CMD9_FSTAT:
      return output_fits(arguments + 2, sizeof(FILINFO), _Alignof(FILINFO));
    case IPC_CMD9_FREAD_DIR:
      // Division avoids count*sizeof(FILINFO) overflow before the comparison.
      return arguments[5] <= arguments[1] / sizeof(FILINFO) &&
             !(arguments[0] & (_Alignof(FILINFO) - 1)) &&
             output_fits(arguments + 2, sizeof(u32), 4);
    case IPC_CMD9_FCLOCK:
      return !(arguments[0] & 31) && arguments[0] >= 0x20000000u &&
             arguments[0] <= 0x201fffe0u;
    case IPC_CMD9_PRNG_GET_SEED:
    case IPC_CMD9_PRNG_GET_RAND0:
    case IPC_CMD9_PRNG_GET_RAND1:
      return output_fits(arguments, sizeof(u32), 4);
    case IPC_CMD9_NWM:
      // Preserve the loader's stricter operation-specific validation. Empty
      // descriptors are intentional for READ input and CLOSE input/output.
      return arguments[1] <= NWM_IO_MAX && arguments[3] <= NWM_IO_MAX;
    default:
      return true;
  }
}

bool firmftp_ipc_string_valid(const char *text, uint32_t capacity) {
  return text && capacity && capacity <= kPathCapacity &&
         memchr(text, 0, capacity) != NULL;
}

bool firmftp_ipc_paths_valid(uint32_t command, const uint32_t *arguments) {
  for (unsigned i = 0; i < path_count(command); ++i) {
    if (!firmftp_ipc_string_valid((const char *)(uintptr_t)arguments[2 * i],
                                  arguments[2 * i + 1])) {
      return false;
    }
  }
  return true;
}
