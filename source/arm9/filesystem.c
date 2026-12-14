/*
 *   This file is part of libn3ds
 *   Copyright (C) 2024 derrek, profi200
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
// This application-context owner retains the donor fs.h API and FatFs
// backend. Handle lifetime, ancestor locks and publication policy live here;
// the platform patch only supplies configuration and native disk I/O.

#include "types.h"
#include "error_codes.h"
#include "fs.h"
#include "fatfs/source/ff.h"
#include "storage_space.h"
#include <string.h>
#define FS_TRACKED_PATH 1152u

// ARM9 application context owns all handles. Keep paths with live handles to
// reject directory mutations through ancestors and FAT short-name aliases.
// Failed closes retain their slots and locks until cleanup can retry.

static const char *const drive_paths[FS_MAX_DRIVES] = {FS_DRIVE_NAMES};
static struct {
  FATFS volumes[FS_MAX_DRIVES];

  FIL files[FS_MAX_FILES];
  u64 file_bitmap[(FS_MAX_FILES + 63) / 64];
  u32 file_count;
  char file_paths[FS_MAX_FILES][FS_TRACKED_PATH];

  DIR directories[FS_MAX_DIRS];
  u32 directory_bitmap;
  u32 directory_count;
  char directory_paths[FS_MAX_DIRS][FS_TRACKED_PATH];
} filesystem_state = {0};

static Result fatfs_result(FRESULT fr) {
  if (fr != FR_OK) {
    return fr + RES_FR_DISK_ERR - 1;
  } else {
    return RES_OK;
  }
}

static u32 find_unused_file_slot(void) {
  if (filesystem_state.file_count >= FS_MAX_FILES) {
    return (u32)-1;
  }

  u32 i = 0;
  do {
    if ((filesystem_state.file_bitmap[i / 64] & (1ULL << (i % 64))) == 0) {
      break;
    }
  } while (++i < FS_MAX_FILES);

  return i;
}

static bool file_handle_valid(FHandle h) {
  return h < FS_MAX_FILES &&
         (filesystem_state.file_bitmap[h / 64] & (1ULL << (h % 64))) != 0;
}

static u32 find_unused_directory_slot(void) {
  if (filesystem_state.directory_count >= FS_MAX_DIRS) {
    return (u32)-1;
  }

  u32 i = 0;
  do {
    if ((filesystem_state.directory_bitmap & BIT(i)) == 0) {
      break;
    }
  } while (++i < FS_MAX_DIRS);

  return i;
}

static bool directory_handle_valid(DHandle h) {
  return h < FS_MAX_DIRS && (filesystem_state.directory_bitmap & BIT(h)) != 0;
}

Result fMount(FsDrive drive) {
  if (drive >= FS_MAX_DRIVES) {
    return RES_FR_INVALID_DRIVE;
  }

  return fatfs_result(
      f_mount(&filesystem_state.volumes[drive], drive_paths[drive], 1));
}

Result fUnmount(FsDrive drive) {
  if (drive >= FS_MAX_DRIVES) {
    return RES_FR_INVALID_DRIVE;
  }

  return fatfs_result(f_mount(NULL, drive_paths[drive], 0));
}

Result fGetFree(FsDrive drive, u64 *const size) {
  if (drive >= FS_MAX_DRIVES) {
    return RES_FR_INVALID_DRIVE;
  }

  DWORD freeClusters;
  FATFS *fs;
  Result res = fatfs_result(f_getfree(drive_paths[drive], &freeClusters, &fs));
  if (res == RES_OK) {
    if (size) {
      *size = (u64)(freeClusters * fs->csize) * 512u;
    }
  }

  return res;
}

void firmftp_filesystem_space_step(void) {
  FATFS *fs = &filesystem_state.volumes[FS_DRIVE_SDMC];
  if (fs->fs_type == FS_FAT16 || fs->fs_type == FS_FAT32) {
    // Optional telemetry. FatFs retains partial progress and disables further
    // work on error until remount; unknown usage must not stop FTP service.
    (void)f_getfree_step(fs);
  }
}

uint32_t firmftp_filesystem_space(StorageSpace *space) {
  if (!space) {
    return RES_INVALID_ARG;
  }
  memset(space, 0, sizeof(*space));
  const FATFS *fs = &filesystem_state.volumes[FS_DRIVE_SDMC];
  if (!fs->fs_type || fs->n_fatent < 2 || !fs->csize) {
    return RES_FR_NOT_READY;
  }
  uint64_t cluster_bytes = (uint64_t)fs->csize * 512u;
  space->total_bytes = (uint64_t)(fs->n_fatent - 2) * cluster_bytes;
  space->valid = STORAGE_SPACE_TOTAL_VALID;
  space->dirty_on_mount = fs->dirty_on_mount;
  // FatFs updates this count as clusters are allocated/freed. An invalid
  // FSInfo count stays unknown until the incremental scan completes.
  if (fs->free_clst <= fs->n_fatent - 2) {
    space->free_bytes = (uint64_t)fs->free_clst * cluster_bytes;
    space->valid |= STORAGE_SPACE_FREE_VALID;
  }
  return RES_OK;
}

Result fOpen(FHandle *const hOut, const char *const path, u8 mode) {
  if (hOut == NULL || !path || strlen(path) >= FS_TRACKED_PATH) {
    return RES_INVALID_ARG;
  }
  const u32 slot = find_unused_file_slot();
  if (slot == (u32)-1) {
    return RES_FR_TOO_MANY_OPEN_FILES;
  }

  Result res = fatfs_result(f_open(&filesystem_state.files[slot], path, mode));
  if (res == RES_OK) {
    filesystem_state.file_bitmap[slot / 64] |= (1ULL << (slot % 64));
    filesystem_state.file_count++;
    strcpy(filesystem_state.file_paths[slot], path);
    *hOut = (FHandle)slot;
  }

  return res;
}

Result fRead(FHandle h, void *const buf, u32 size, u32 *const bytesRead) {
  if (!file_handle_valid(h)) {
    return RES_FR_INVALID_OBJECT;
  }

  UINT tmpBytesRead;
  Result res = fatfs_result(
      f_read(&filesystem_state.files[h], buf, size, &tmpBytesRead));

  if (bytesRead != NULL) {
    *bytesRead = tmpBytesRead;
  }

  return res;
}

Result fWrite(FHandle h,
              const void *const buf,
              u32 size,
              u32 *const bytesWritten) {
  if (!file_handle_valid(h)) {
    return RES_FR_INVALID_OBJECT;
  }

  UINT tmpBytesWritten;
  Result res = fatfs_result(
      f_write(&filesystem_state.files[h], buf, size, &tmpBytesWritten));

  if (bytesWritten != NULL) {
    *bytesWritten = tmpBytesWritten;
  }

  return res;
}

Result fSync(FHandle h) {
  if (!file_handle_valid(h)) {
    return RES_FR_INVALID_OBJECT;
  }

  return fatfs_result(f_sync(&filesystem_state.files[h]));
}

Result fLseek(FHandle h, u32 off) {
  if (!file_handle_valid(h)) {
    return RES_FR_INVALID_OBJECT;
  }

  return fatfs_result(f_lseek(&filesystem_state.files[h], off));
}

u32 fTell(FHandle h) {
  if (!file_handle_valid(h)) {
    return 0;
  }

  return f_tell(&filesystem_state.files[h]);
}

u32 fSize(FHandle h) {
  if (!file_handle_valid(h)) {
    return 0;
  }

  return f_size(&filesystem_state.files[h]);
}

Result fClose(FHandle h) {
  if (filesystem_state.file_count == 0 || !file_handle_valid(h)) {
    return RES_FR_INVALID_OBJECT;
  }

  Result res = fatfs_result(f_close(&filesystem_state.files[h]));
  if (res != RES_OK) {
    return res;  // Keep failed handles/locks reserved until shutdown
                 // retry.
  }
  filesystem_state.file_bitmap[h / 64] &= ~(1ULL << (h % 64));
  filesystem_state.file_count--;

  return res;
}

Result fStat(const char *const path, FILINFO *const fi) {
  return fatfs_result(f_stat(path, fi));
}

Result fChdir(const char *const path) {
  return fatfs_result(f_chdir(path));
}

Result fOpenDir(DHandle *const hOut, const char *const path) {
  if (hOut == NULL || !path || strlen(path) >= FS_TRACKED_PATH) {
    return RES_INVALID_ARG;
  }
  const u32 slot = find_unused_directory_slot();
  if (slot == (u32)-1) {
    return RES_FR_TOO_MANY_OPEN_FILES;
  }

  Result res =
      fatfs_result(f_opendir(&filesystem_state.directories[slot], path));
  if (res == RES_OK) {
    filesystem_state.directory_bitmap |= BIT(slot);
    filesystem_state.directory_count++;
    strcpy(filesystem_state.directory_paths[slot], path);
    *hOut = (DHandle)slot;
  }

  return res;
}

Result fReadDir(DHandle h, FILINFO *const fi, u32 num, u32 *const entriesRead) {
  if (!directory_handle_valid(h)) {
    return RES_FR_INVALID_OBJECT;
  }
  // TODO: Check for insanely high num?

  u32 i;
  DIR *const dir = &filesystem_state.directories[h];
  Result res = RES_OK;
  for (i = 0; i < num; i++) {
    res = fatfs_result(f_readdir(dir, &fi[i]));

    if (res != RES_OK || fi[i].fname[0] == 0) {
      break;
    }
  }

  if (entriesRead != NULL) {
    *entriesRead = i;
  }

  return res;
}

Result fCloseDir(DHandle h) {
  if (filesystem_state.directory_count == 0 || !directory_handle_valid(h)) {
    return RES_FR_INVALID_OBJECT;
  }

  Result res = fatfs_result(f_closedir(&filesystem_state.directories[h]));
  if (res != RES_OK) {
    return res;
  }
  filesystem_state.directory_bitmap &= ~BIT(h);
  filesystem_state.directory_count--;

  return res;
}

Result fMkdir(const char *const path) {
  return fatfs_result(f_mkdir(path));
}

/* FatFs FF_FS_LOCK protects the exact object, including SFN aliases. It does
 * not lock ancestors. Before moving a directory, resolve every ancestor of
 * each owned open path and compare FAT cluster identity, never name prefixes.
 * One ARM9 owner serializes this check with the following metadata mutation.
 * Paths are bounded at open; errors fail closed. No recursion or heap growth.
 */
static Result ancestor_busy(const char *path) {
  FILINFO info;
  Result result = fStat(path, &info);
  if (result || !(info.fattrib & AM_DIR)) {
    return result;
  }
  DIR target;
  FRESULT fat_result = f_opendir(&target, path);
  if (fat_result) {
    return fatfs_result(fat_result);
  }
  DWORD directory_cluster = target.obj.sclust;
  FATFS *filesystem = target.obj.fs;
  fat_result = f_closedir(&target);
  if (fat_result) {
    return fatfs_result(fat_result);
  }
  for (unsigned i = 0; i < FS_MAX_FILES + FS_MAX_DIRS; ++i) {
    bool is_directory = i >= FS_MAX_FILES;
    unsigned slot = is_directory ? i - FS_MAX_FILES : i;
    if (is_directory ? !directory_handle_valid(slot)
                     : !file_handle_valid(slot)) {
      continue;
    }
    char parent[FS_TRACKED_PATH];
    strcpy(parent,
           is_directory ? filesystem_state.directory_paths[slot]
                        : filesystem_state.file_paths[slot]);
    /* Native callers always use absolute sdmc:/ paths. Refuse an untracked
     * relative path rather than make an unsafe ancestry assumption. */
    if (strncmp(parent, "sdmc:/", 6)) {
      return RES_FR_LOCKED;
    }
    if (!is_directory) {
      char *slash = strrchr(parent, '/');
      slash[1] = 0;
    }
    for (;;) {
      DIR dir;
      fat_result = f_opendir(&dir, parent);
      if (fat_result) {
        return fatfs_result(fat_result);
      }
      bool same_directory =
          dir.obj.fs == filesystem && dir.obj.sclust == directory_cluster;
      fat_result = f_closedir(&dir);
      if (fat_result) {
        return fatfs_result(fat_result);
      }
      if (same_directory) {
        return RES_FR_LOCKED;
      }
      size_t parent_length = strlen(parent);
      while (parent_length > 6 && parent[parent_length - 1] == '/') {
        parent[--parent_length] = 0;
      }
      if (parent_length <= 6) {
        break;
      }
      char *slash = strrchr(parent, '/');
      slash[1] = 0;
    }
  }
  return RES_OK;
}

/* Direct STOR owns a FatFs writer lock through final sync/close. Validate a
 * restart offset after acquiring it; never extend a file on a stale SIZE. */
Result fOpenUpload(FHandle *handle, const char *path, u32 offset) {
  Result result = fOpen(
      handle, path, FA_WRITE | (offset ? FA_OPEN_EXISTING : FA_CREATE_ALWAYS));
  if (result) {
    return result;
  }
  if (offset > fSize(*handle)) {
    result = RES_FR_INVALID_PARAMETER;
  } else if (offset) {
    result = fLseek(*handle, offset);
  }
  if (result) {
    Result close_result = fClose(*handle);
    return close_result ? close_result : result;
  }
  return RES_OK;
}
Result fTruncate(FHandle handle) {
  if (!file_handle_valid(handle)) {
    return RES_FR_INVALID_OBJECT;
  }
  return fatfs_result(f_truncate(&filesystem_state.files[handle]));
}
/* f_utime itself does not participate in FatFs sharing locks. Check the exact
 * object through an exclusive non-truncating open, or directory ancestors,
 * under this serialized ARM9 owner before changing metadata. */
Result fUtime(const char *path, u32 timestamp) {
  if (!path || strlen(path) >= FS_TRACKED_PATH || !(timestamp >> 16)) {
    return RES_INVALID_ARG;
  }
  FILINFO info;
  Result result = fStat(path, &info);
  if (result) {
    return result;
  }
  if (info.fattrib & AM_DIR) {
    result = ancestor_busy(path);
    if (result) {
      return result;
    }
  } else {
    FHandle handle;
    result = fOpen(&handle, path, FA_WRITE | FA_OPEN_EXISTING);
    if (result) {
      return result;
    }
    result = fClose(handle);
    if (result) {
      return result;
    }
  }
  memset(&info, 0, sizeof(info));
  info.fdate = timestamp >> 16;
  info.ftime = timestamp & 0xffff;
  return fatfs_result(
      f_utime(path, &info)); /* Includes sync_fs; never claim early success. */
}

Result fRename(const char *const old, const char *const _new) {
  Result result = ancestor_busy(old);
  if (result) {
    return result;
  }
  FILINFO info;
  result = fStat(old, &info);
  if (result) {
    return result;
  }
  if (info.fattrib & AM_DIR) {
    DIR source;
    FRESULT fat_result = f_opendir(&source, old);
    if (fat_result) {
      return fatfs_result(fat_result);
    }
    DWORD directory_cluster = source.obj.sclust;
    FATFS *filesystem = source.obj.fs;
    fat_result = f_closedir(&source);
    if (fat_result) {
      return fatfs_result(fat_result);
    }
    /* FatFs leaves the prohibition on moving a directory into itself to its
     * caller. Resolve destination ancestors, including aliases, before writing.
     */
    char parent[FS_TRACKED_PATH];
    if (strlen(_new) >= sizeof(parent) || strncmp(_new, "sdmc:/", 6)) {
      return RES_INVALID_ARG;
    }
    strcpy(parent, _new);
    char *slash = strrchr(parent, '/');
    slash[1] = 0;
    for (;;) {
      DIR dir;
      fat_result = f_opendir(&dir, parent);
      if (fat_result) {
        return fatfs_result(fat_result);
      }
      bool same_directory =
          dir.obj.fs == filesystem && dir.obj.sclust == directory_cluster;
      fat_result = f_closedir(&dir);
      if (fat_result) {
        return fatfs_result(fat_result);
      }
      if (same_directory) {
        return RES_FR_DENIED;
      }
      size_t parent_length = strlen(parent);
      while (parent_length > 6 && parent[parent_length - 1] == '/') {
        parent[--parent_length] = 0;
      }
      if (parent_length <= 6) {
        break;
      }
      slash = strrchr(parent, '/');
      slash[1] = 0;
    }
  }
  return fatfs_result(f_rename(old, _new));
}

Result fUnlink(const char *const path) {
  Result res = ancestor_busy(path);
  return res ? res : fatfs_result(f_unlink(path));
}

Result fRemove(const char *path, bool directory) {
  FILINFO info;
  Result res = fStat(path, &info);
  if (res) {
    return res;
  }
  if (!!(info.fattrib & AM_DIR) != directory) {
    return RES_FR_DENIED;
  }
  return fUnlink(path);  // FatFs refuses nonempty directories, never recursive.
}

// Reserve a fresh backup before moving the destination. Retain names on
// ambiguous failures; rename/rollback is not power-loss atomic, and cleanup
// failure must still be reported to the caller.
Result fReplace(const char *temporary,
                const char *destination,
                const char *backup) {
  FILINFO info;
  Result res = fStat(destination, &info);
  if (res == RES_FR_NO_FILE) {
    return fRename(temporary, destination);
  }
  if (res) {
    return res;
  }
  if (info.fattrib & AM_DIR) {
    return RES_FR_DENIED;
  }
  res = fStat(backup, &info);
  if (!res) {
    return RES_FR_EXIST;  // Never adopt/delete an existing backup.
  }
  if (res != RES_FR_NO_FILE) {
    return res;
  }
  res = fRename(destination, backup);  // FF_FS_LOCK also rejects open readers.
  if (res) {
    return res;  // An I/O error may be ambiguous: retain every name.
  }
  res = fRename(temporary, destination);
  if (res) {
    /* Restore the old name only when the new name is definitely absent.
     * If inspection or rollback fails, retain both owned files for recovery. */
    if (fStat(destination, &info) == RES_FR_NO_FILE) {
      (void)fRename(backup, destination);
    }
    return res;
  }
  return fUnlink(backup);  // A cleanup error is reported, never fake success.
}

void fsDeinit(void) {
  for (u32 i = 0; i < FS_MAX_FILES; i++) {
    fClose(i);
  }
  for (u32 i = 0; i < FS_MAX_DIRS; i++) {
    fCloseDir(i);
  }
  for (u32 i = 0; i < FS_MAX_DRIVES; i++) {
    fUnmount(i);
  }

  // TODO: Deinit drives.
}
