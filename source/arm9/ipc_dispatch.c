/*
 *   This file is part of open_agb_firm
 *   Copyright (C) 2021 derrek, profi200
 *
 *   This program is free software: you can redistribute it and/or modify
 *   it under the terms of the GNU General Public License as published by
 *   the Free Software Foundation, either version 3 of the License, or
 *   (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *   GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *   along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

// Adapted for firmftp's validated application-context IPC boundary.
#include "ipc_dispatch.h"
#include "ipc_arguments.h"
#include "settings.h"
#include "screenshot.h"
#include "update_native.h"
#include <string.h>
#include "ipc_validate.h"
#include "types.h"
#include "fs.h"
#include "drivers/cache.h"
#include "drivers/prng.h"
#include "debug.h"
#include "nwm_native.h"
#include "storage_space.h"
#include "sd_eject.h"

extern u32 firmftp_set_clock(u32 address);

uint32_t firmftp_ipc_dispatch(uint32_t command, const uint32_t *arguments) {
  if (!firmftp_ipc_valid(command, arguments)) {
    return RES_INVALID_ARG;
  }
  // Reject new SD work before borrowing any buffers. In particular, never
  // unmount, sync or retry a close against a card inserted after removal.
  // Private NAND cleanup and non-filesystem commands remain independent.
  if (sd_eject_poll() && command != IPC_CMD9_NWM &&
      command != IPC_CMD9_FCLOCK && command != IPC_CMD9_PRNG_GET_SEED &&
      command != IPC_CMD9_PRNG_GET_RAND0 &&
      command != IPC_CMD9_PRNG_GET_RAND1) {
    if (command == IPC_CMD9_PREPARE_POWER || command == IPC_CMD9_FSIZE ||
        command == IPC_CMD9_FTELL) {
      return 0;
    }
    return RES_SD_CARD_REMOVED;
  }
  const unsigned send_buffers = IPC_CMD_SEND_BUFS_MASK(command);
  const unsigned receive_buffers = IPC_CMD_RECV_BUFS_MASK(command);
  for (unsigned index = 0; index < send_buffers; ++index) {
    const void *pointer = ipc_buffer_pointer(arguments, index);
    uint32_t bytes = ipc_buffer_size(arguments, index);
    if (pointer && bytes) {
      invalidateDCacheRange(pointer, bytes);
    }
  }
  // Path bytes are inspected only after acquiring the input cache lines.
  if (!firmftp_ipc_paths_valid(command, arguments)) {
    return RES_INVALID_ARG;
  }
  uint32_t result = RES_OK;
  switch (command) {
    // Filesystem API.
    case IPC_CMD9_FMOUNT:
      result = fMount(ipc_parameter(arguments, command, 0));
      break;
    case IPC_CMD9_FUNMOUNT:
      result = fUnmount(ipc_parameter(arguments, command, 0));
      break;
    case IPC_CMD9_FGETFREE:
      result = fGetFree(ipc_parameter(arguments, command, 0),
                        (u64 *)ipc_buffer_pointer(arguments, 0));
      break;
    case IPC_CMD9_UPDATE_PATH:
      memset(ipc_buffer_pointer(arguments, 0), 0, UPDATE_PATH_MAX);
      result = update_target_native(ipc_buffer_pointer(arguments, 0));
      break;
    case IPC_CMD9_UPDATE_FALLBACK:
    case IPC_CMD9_UPDATE_INSTALL:
      memset(ipc_buffer_pointer(arguments, 2), 0, 32);
      result = update_install_native(ipc_buffer_pointer(arguments, 1),
                                     ipc_buffer_size(arguments, 1),
                                     ipc_buffer_pointer(arguments, 0),
                                     command == IPC_CMD9_UPDATE_FALLBACK);
      break;
    case IPC_CMD9_SCREENSHOT_SAVE:
      result = screenshot_save_native(ipc_buffer_pointer(arguments, 0),
                                      ipc_buffer_size(arguments, 0));
      break;
    case IPC_CMD9_SETTINGS_SAVE:
      memset(ipc_buffer_pointer(arguments, 1), 0, 32);
      result = settings_save_native(ipc_buffer_pointer(arguments, 0));
      break;
    case IPC_CMD9_FSPACE:
      result = firmftp_filesystem_space(ipc_buffer_pointer(arguments, 0));
      break;
    case IPC_CMD9_FOPEN:
      result = fOpen((FHandle *)ipc_buffer_pointer(arguments, 1),
                     (const char *const)ipc_buffer_pointer(arguments, 0),
                     ipc_parameter(arguments, command, 0));
      break;
    case IPC_CMD9_FREAD:
      result = fRead(ipc_parameter(arguments, command, 0),
                     (void *const)ipc_buffer_pointer(arguments, 0),
                     ipc_buffer_size(arguments, 0),
                     (u32 *const)ipc_buffer_pointer(arguments, 1));
      break;
    case IPC_CMD9_FWRITE:
      result = fWrite(ipc_parameter(arguments, command, 0),
                      (const void *const)ipc_buffer_pointer(arguments, 0),
                      ipc_buffer_size(arguments, 0),
                      (u32 *const)ipc_buffer_pointer(arguments, 1));
      break;
    case IPC_CMD9_FSYNC:
      result = fSync(ipc_parameter(arguments, command, 0));
      break;
    case IPC_CMD9_FLSEEK:
      result = fLseek(ipc_parameter(arguments, command, 0),
                      ipc_parameter(arguments, command, 1));
      break;
    case IPC_CMD9_FTELL:
      result = fTell(ipc_parameter(arguments, command, 0));
      break;
    case IPC_CMD9_FSIZE:
      result = fSize(ipc_parameter(arguments, command, 0));
      break;
    case IPC_CMD9_FCLOSE:
      result = fClose(ipc_parameter(arguments, command, 0));
      break;
    case IPC_CMD9_FSTAT:
      result = fStat((const char *const)ipc_buffer_pointer(arguments, 0),
                     (FILINFO *const)ipc_buffer_pointer(arguments, 1));
      break;
    case IPC_CMD9_FCHDIR:
      result = fChdir((const char *const)ipc_buffer_pointer(arguments, 0));
      break;
    case IPC_CMD9_FOPEN_DIR:
      result = fOpenDir((DHandle *const)ipc_buffer_pointer(arguments, 1),
                        (const char *const)ipc_buffer_pointer(arguments, 0));
      break;
    case IPC_CMD9_FREAD_DIR:
      result = fReadDir(ipc_parameter(arguments, command, 0),
                        (FILINFO *const)ipc_buffer_pointer(arguments, 0),
                        ipc_parameter(arguments, command, 1),
                        (u32 *const)ipc_buffer_pointer(arguments, 1));
      break;
    case IPC_CMD9_FCLOSE_DIR:
      result = fCloseDir(ipc_parameter(arguments, command, 0));
      break;
    case IPC_CMD9_FMKDIR:
      result = fMkdir((const char *const)ipc_buffer_pointer(arguments, 0));
      break;
    case IPC_CMD9_FRENAME:
      result = fRename((const char *const)ipc_buffer_pointer(arguments, 0),
                       (const char *const)ipc_buffer_pointer(arguments, 1));
      break;
    case IPC_CMD9_FREMOVE:
      result = fRemove((const char *)ipc_buffer_pointer(arguments, 0),
                       ipc_parameter(arguments, command, 0) != 0);
      break;
    case IPC_CMD9_FREPLACE:
      result = fReplace((const char *)ipc_buffer_pointer(arguments, 0),
                        (const char *)ipc_buffer_pointer(arguments, 1),
                        (const char *)ipc_buffer_pointer(arguments, 2));
      break;
    case IPC_CMD9_FUNLINK:
      result = fUnlink((const char *const)ipc_buffer_pointer(arguments, 0));
      break;

    case IPC_CMD9_FUPLOAD_OPEN:
      result = fOpenUpload((FHandle *)ipc_buffer_pointer(arguments, 1),
                           (const char *)ipc_buffer_pointer(arguments, 0),
                           ipc_parameter(arguments, command, 0));
      break;
    case IPC_CMD9_FTRUNCATE:
      result = fTruncate(ipc_parameter(arguments, command, 0));
      break;
    case IPC_CMD9_FUTIME:
      result = fUtime((const char *)ipc_buffer_pointer(arguments, 0),
                      ipc_parameter(arguments, command, 0));
      break;
    case IPC_CMD9_FCLOCK:
      result = firmftp_set_clock(ipc_parameter(arguments, command, 0));
      break;

    case IPC_CMD9_NWM:
      result =
          nwm_native_command((const void *)ipc_buffer_pointer(arguments, 0),
                             ipc_buffer_size(arguments, 0),
                             (void *)ipc_buffer_pointer(arguments, 1),
                             ipc_buffer_size(arguments, 1),
                             ipc_parameter(arguments, command, 0),
                             ipc_parameter(arguments, command, 1),
                             ipc_parameter(arguments, command, 2));
      break;

    // PRNG API.
    case IPC_CMD9_PRNG_GET_SEED:
      *(u32 *)ipc_buffer_pointer(arguments, 0) = PRNG_GetSeed();
      break;
    case IPC_CMD9_PRNG_GET_RAND0:
      *(u32 *)ipc_buffer_pointer(arguments, 0) = PRNG_GetRand0();
      break;
    case IPC_CMD9_PRNG_GET_RAND1:
      *(u32 *)ipc_buffer_pointer(arguments, 0) = PRNG_GetRand1();
      break;

    // Miscellaneous API.
    case IPC_CMD9_PREPARE_POWER:
      fsDeinit();
      break;
    default:
      panic();
  }

  // Output ownership returns even when an operation fails. Callers inspect the
  // result before consuming data; they must still collect the completed reply.
  for (unsigned index = send_buffers; index < send_buffers + receive_buffers;
       ++index) {
    const void *pointer = ipc_buffer_pointer(arguments, index);
    uint32_t bytes = ipc_buffer_size(arguments, index);
    if (pointer && bytes) {
      flushDCacheRange(pointer, bytes);
    }
  }
  return result;
}
