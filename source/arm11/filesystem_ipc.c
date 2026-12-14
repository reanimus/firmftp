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

// Derived from libn3ds fs.c; original notice retained above.
// Synchronous configuration/root-validation calls retain the donor fs.h API.
// PXI copies argument words, performs cache handoff and waits for completion.
// Callers own aligned buffers/cache lines and must serialize with async FTP/log
// operations before entering these wrappers. No additional storage owner.

#include <string.h>
#include "types.h"
#include "error_codes.h"
#include "fs.h"
#include "ipc_arguments.h"
#include "drivers/pxi.h"
#include "sd_eject.h"

bool sd_eject_received(void) {
  return getPxiRegs()->sync_recvd == SD_EJECT_SIGNAL;
}

Result fMount(FsDrive drive) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FMOUNT)] = {0};
  ipc_set_parameter(arguments, IPC_CMD9_FMOUNT, 0, drive);
  return PXI_sendCmd(
      IPC_CMD9_FMOUNT, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FMOUNT));
}

Result fUnmount(FsDrive drive) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FUNMOUNT)] = {0};
  ipc_set_parameter(arguments, IPC_CMD9_FUNMOUNT, 0, drive);
  return PXI_sendCmd(
      IPC_CMD9_FUNMOUNT, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FUNMOUNT));
}

Result fGetFree(FsDrive drive, u64 *const size) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FGETFREE)] = {0};
  ipc_set_buffer(arguments, 0, size, sizeof(u64));
  ipc_set_parameter(arguments, IPC_CMD9_FGETFREE, 0, drive);
  return PXI_sendCmd(
      IPC_CMD9_FGETFREE, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FGETFREE));
}

Result fOpen(FHandle *const hOut, const char *const path, u8 mode) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FOPEN)] = {0};
  ipc_set_buffer(arguments, 0, path, strlen(path) + 1);
  ipc_set_buffer(arguments, 1, hOut, sizeof(FHandle));
  ipc_set_parameter(arguments, IPC_CMD9_FOPEN, 0, mode);
  return PXI_sendCmd(
      IPC_CMD9_FOPEN, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FOPEN));
}

Result fRead(FHandle h, void *const buf, u32 size, u32 *const bytesRead) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FREAD)] = {0};
  ipc_set_buffer(arguments, 0, buf, size);
  ipc_set_buffer(arguments, 1, bytesRead, sizeof(u32));
  ipc_set_parameter(arguments, IPC_CMD9_FREAD, 0, h);
  return PXI_sendCmd(
      IPC_CMD9_FREAD, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FREAD));
}

Result fWrite(FHandle h,
              const void *const buf,
              u32 size,
              u32 *const bytesWritten) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FWRITE)] = {0};
  ipc_set_buffer(arguments, 0, buf, size);
  ipc_set_buffer(arguments, 1, bytesWritten, sizeof(u32));
  ipc_set_parameter(arguments, IPC_CMD9_FWRITE, 0, h);
  return PXI_sendCmd(
      IPC_CMD9_FWRITE, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FWRITE));
}

Result fSync(FHandle h) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FSYNC)] = {0};
  ipc_set_parameter(arguments, IPC_CMD9_FSYNC, 0, h);
  return PXI_sendCmd(
      IPC_CMD9_FSYNC, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FSYNC));
}

Result fLseek(FHandle h, u32 off) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FLSEEK)] = {0};
  ipc_set_parameter(arguments, IPC_CMD9_FLSEEK, 0, h);
  ipc_set_parameter(arguments, IPC_CMD9_FLSEEK, 1, off);
  return PXI_sendCmd(
      IPC_CMD9_FLSEEK, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FLSEEK));
}

u32 fTell(FHandle h) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FTELL)] = {0};
  ipc_set_parameter(arguments, IPC_CMD9_FTELL, 0, h);
  return PXI_sendCmd(
      IPC_CMD9_FTELL, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FTELL));
}

u32 fSize(FHandle h) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FSIZE)] = {0};
  ipc_set_parameter(arguments, IPC_CMD9_FSIZE, 0, h);
  return PXI_sendCmd(
      IPC_CMD9_FSIZE, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FSIZE));
}

Result fClose(FHandle h) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FCLOSE)] = {0};
  ipc_set_parameter(arguments, IPC_CMD9_FCLOSE, 0, h);
  return PXI_sendCmd(
      IPC_CMD9_FCLOSE, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FCLOSE));
}

Result fStat(const char *const path, FILINFO *const fi) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FSTAT)] = {0};
  ipc_set_buffer(arguments, 0, path, strlen(path) + 1);
  ipc_set_buffer(arguments, 1, fi, sizeof(FILINFO));
  return PXI_sendCmd(
      IPC_CMD9_FSTAT, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FSTAT));
}

Result fChdir(const char *const path) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FCHDIR)] = {0};
  ipc_set_buffer(arguments, 0, path, strlen(path) + 1);
  return PXI_sendCmd(
      IPC_CMD9_FCHDIR, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FCHDIR));
}

Result fOpenDir(DHandle *const hOut, const char *const path) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FOPEN_DIR)] = {0};
  ipc_set_buffer(arguments, 0, path, strlen(path) + 1);
  ipc_set_buffer(arguments, 1, hOut, sizeof(DHandle));
  return PXI_sendCmd(
      IPC_CMD9_FOPEN_DIR, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FOPEN_DIR));
}

Result fReadDir(DHandle h, FILINFO *const fi, u32 num, u32 *const entriesRead) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FREAD_DIR)] = {0};
  ipc_set_buffer(arguments, 0, fi, sizeof(FILINFO) * num);
  ipc_set_buffer(arguments, 1, entriesRead, sizeof(u32));
  ipc_set_parameter(arguments, IPC_CMD9_FREAD_DIR, 0, h);
  ipc_set_parameter(arguments, IPC_CMD9_FREAD_DIR, 1, num);
  return PXI_sendCmd(
      IPC_CMD9_FREAD_DIR, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FREAD_DIR));
}

Result fCloseDir(DHandle h) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FCLOSE_DIR)] = {0};
  ipc_set_parameter(arguments, IPC_CMD9_FCLOSE_DIR, 0, h);
  return PXI_sendCmd(
      IPC_CMD9_FCLOSE_DIR, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FCLOSE_DIR));
}

Result fMkdir(const char *const path) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FMKDIR)] = {0};
  ipc_set_buffer(arguments, 0, path, strlen(path) + 1);
  return PXI_sendCmd(
      IPC_CMD9_FMKDIR, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FMKDIR));
}

Result fRename(const char *const old, const char *const _new) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FRENAME)] = {0};
  ipc_set_buffer(arguments, 0, old, strlen(old) + 1);
  ipc_set_buffer(arguments, 1, _new, strlen(_new) + 1);
  return PXI_sendCmd(
      IPC_CMD9_FRENAME, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FRENAME));
}

Result fUnlink(const char *const path) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FUNLINK)] = {0};
  ipc_set_buffer(arguments, 0, path, strlen(path) + 1);
  return PXI_sendCmd(
      IPC_CMD9_FUNLINK, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FUNLINK));
}
