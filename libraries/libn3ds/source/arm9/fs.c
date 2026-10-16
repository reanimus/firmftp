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

#include "types.h"
#include "error_codes.h"
#include "fs.h"
#include "fatfs/source/ff.h"
#include <string.h>
#define FS_TRACKED_PATH 1152u


static const char *const g_fsPathTable[FS_MAX_DRIVES] = {FS_DRIVE_NAMES};
static struct
{
	FATFS fsTable[FS_MAX_DRIVES];

	FIL fTable[FS_MAX_FILES];
	u64 fBitmap[(FS_MAX_FILES+63)/64];
	u32 fHandles;
	char fPaths[FS_MAX_FILES][FS_TRACKED_PATH];

	DIR dTable[FS_MAX_DIRS];
	u32 dBitmap;
	u32 dHandles;
	char dPaths[FS_MAX_DIRS][FS_TRACKED_PATH];
} g_fsState = {0};



static Result fres2Res(FRESULT fr)
{
	if(fr != FR_OK) return fr + RES_FR_DISK_ERR - 1;
	else            return RES_OK;
}

static u32 findUnusedFileSlot(void)
{
	if(g_fsState.fHandles >= FS_MAX_FILES) return (u32)-1;

	u32 i = 0;
	do
	{
		if((g_fsState.fBitmap[i/64] & (1ULL << (i%64))) == 0) break;
	} while(++i < FS_MAX_FILES);

	return i;
}

static bool isFileHandleValid(FHandle h)
{
	return h < FS_MAX_FILES && (g_fsState.fBitmap[h/64] & (1ULL << (h%64))) != 0;
}

static u32 findUnusedDirSlot(void)
{
	if(g_fsState.dHandles >= FS_MAX_DIRS) return (u32)-1;

	u32 i = 0;
	do
	{
		if((g_fsState.dBitmap & BIT(i)) == 0) break;
	} while(++i < FS_MAX_DIRS);

	return i;
}

static bool isDirHandleValid(DHandle h)
{
	return h < FS_MAX_DIRS && (g_fsState.dBitmap & BIT(h)) != 0;
}

Result fMount(FsDrive drive)
{
	if(drive >= FS_MAX_DRIVES) return RES_FR_INVALID_DRIVE;

	return fres2Res(f_mount(&g_fsState.fsTable[drive], g_fsPathTable[drive], 1));
}

Result fUnmount(FsDrive drive)
{
	if(drive >= FS_MAX_DRIVES) return RES_FR_INVALID_DRIVE;

	return fres2Res(f_mount(NULL, g_fsPathTable[drive], 0));
}

Result fGetFree(FsDrive drive, u64 *const size)
{
	if(drive >= FS_MAX_DRIVES) return RES_FR_INVALID_DRIVE;

	DWORD freeClusters;
	FATFS *fs;
	Result res = fres2Res(f_getfree(g_fsPathTable[drive], &freeClusters, &fs));
	if(res == RES_OK)
	{
		if(size) *size = (u64)(freeClusters * fs->csize) * 512u;
	}

	return res;
}

Result fOpen(FHandle *const hOut, const char *const path, u8 mode)
{
	if(hOut == NULL || !path || strlen(path) >= FS_TRACKED_PATH) return RES_INVALID_ARG;
	const u32 slot = findUnusedFileSlot();
	if(slot == (u32)-1) return RES_FR_TOO_MANY_OPEN_FILES;

	Result res = fres2Res(f_open(&g_fsState.fTable[slot], path, mode));
	if(res == RES_OK)
	{
		g_fsState.fBitmap[slot/64] |= (1ULL << (slot%64));
		g_fsState.fHandles++;
		strcpy(g_fsState.fPaths[slot], path);
		*hOut = (FHandle)slot;
	}

	return res;
}

Result fRead(FHandle h, void *const buf, u32 size, u32 *const bytesRead)
{
	if(!isFileHandleValid(h)) return RES_FR_INVALID_OBJECT;

	UINT tmpBytesRead;
	Result res = fres2Res(f_read(&g_fsState.fTable[h], buf, size, &tmpBytesRead));

	if(bytesRead != NULL) *bytesRead = tmpBytesRead;

	return res;
}

Result fWrite(FHandle h, const void *const buf, u32 size, u32 *const bytesWritten)
{
	if(!isFileHandleValid(h)) return RES_FR_INVALID_OBJECT;

	UINT tmpBytesWritten;
	Result res = fres2Res(f_write(&g_fsState.fTable[h], buf, size, &tmpBytesWritten));

	if(bytesWritten != NULL) *bytesWritten = tmpBytesWritten;

	return res;
}

Result fSync(FHandle h)
{
	if(!isFileHandleValid(h)) return RES_FR_INVALID_OBJECT;

	return fres2Res(f_sync(&g_fsState.fTable[h]));
}

Result fLseek(FHandle h, u32 off)
{
	if(!isFileHandleValid(h)) return RES_FR_INVALID_OBJECT;

	return fres2Res(f_lseek(&g_fsState.fTable[h], off));
}

u32 fTell(FHandle h)
{
	if(!isFileHandleValid(h)) return 0;

	return f_tell(&g_fsState.fTable[h]);
}

u32 fSize(FHandle h)
{
	if(!isFileHandleValid(h)) return 0;

	return f_size(&g_fsState.fTable[h]);
}

Result fClose(FHandle h)
{
	if(g_fsState.fHandles == 0 || !isFileHandleValid(h))
		return RES_FR_INVALID_OBJECT;

	Result res = fres2Res(f_close(&g_fsState.fTable[h]));
	if(res != RES_OK) return res; // Keep failed handles/locks reserved until shutdown retry.
	g_fsState.fBitmap[h/64] &= ~(1ULL << (h%64));
	g_fsState.fHandles--;

	return res;
}

Result fStat(const char *const path, FILINFO *const fi)
{
	return fres2Res(f_stat(path, fi));
}

Result fChdir(const char *const path)
{
	return fres2Res(f_chdir(path));
}

Result fOpenDir(DHandle *const hOut, const char *const path)
{
	if(hOut == NULL || !path || strlen(path) >= FS_TRACKED_PATH) return RES_INVALID_ARG;
	const u32 slot = findUnusedDirSlot();
	if(slot == (u32)-1) return RES_FR_TOO_MANY_OPEN_FILES;

	Result res = fres2Res(f_opendir(&g_fsState.dTable[slot], path));
	if(res == RES_OK)
	{
		g_fsState.dBitmap |= BIT(slot);
		g_fsState.dHandles++;
		strcpy(g_fsState.dPaths[slot], path);
		*hOut = (DHandle)slot;
	}

	return res;
}

Result fReadDir(DHandle h, FILINFO *const fi, u32 num, u32 *const entriesRead)
{
	if(!isDirHandleValid(h)) return RES_FR_INVALID_OBJECT;
	// TODO: Check for insanely high num?

	u32 i;
	DIR *const dir = &g_fsState.dTable[h];
	Result res = RES_OK;
	for(i = 0; i < num; i++)
	{
		res = fres2Res(f_readdir(dir, &fi[i]));

		if(res != RES_OK || fi[i].fname[0] == 0) break;
	}

	if(entriesRead != NULL) *entriesRead = i;

	return res;
}

Result fCloseDir(DHandle h)
{
	if(g_fsState.dHandles == 0 || !isDirHandleValid(h))
		return RES_FR_INVALID_OBJECT;

	Result res = fres2Res(f_closedir(&g_fsState.dTable[h]));
	if(res != RES_OK) return res;
	g_fsState.dBitmap &= ~BIT(h);
	g_fsState.dHandles--;

	return res;
}

Result fMkdir(const char *const path)
{
	return fres2Res(f_mkdir(path));
}

/* FatFs FF_FS_LOCK protects the exact object, including SFN aliases. It does
 * not lock ancestors. Before moving a directory, resolve every ancestor of
 * each owned open path and compare FAT cluster identity, never name prefixes.
 * One ARM9 owner serializes this check with the following metadata mutation.
 * Paths are bounded at open; errors fail closed. No recursion or heap growth. */
static Result ancestorBusy(const char *path)
{
 FILINFO info;
 Result res = fStat(path, &info);
 if(res || !(info.fattrib & AM_DIR)) return res;
 DIR target;
 FRESULT fr = f_opendir(&target, path);
 if(fr) return fres2Res(fr);
 DWORD cluster = target.obj.sclust;
 FATFS *volume = target.obj.fs;
 fr = f_closedir(&target);
 if(fr) return fres2Res(fr);
 for(unsigned i = 0; i < FS_MAX_FILES + FS_MAX_DIRS; ++i) {
  bool isDir = i >= FS_MAX_FILES;
  unsigned slot = isDir ? i - FS_MAX_FILES : i;
  if(isDir ? !isDirHandleValid(slot) : !isFileHandleValid(slot)) continue;
  char parent[FS_TRACKED_PATH];
  strcpy(parent, isDir ? g_fsState.dPaths[slot] : g_fsState.fPaths[slot]);
  /* Native callers always use absolute sdmc:/ paths. Refuse an untracked
   * relative path rather than make an unsafe ancestry assumption. */
  if(strncmp(parent, "sdmc:/", 6)) return RES_FR_LOCKED;
  if(!isDir) {char *slash = strrchr(parent, '/'); slash[1] = 0;}
  for(;;) {
   DIR dir;
   fr = f_opendir(&dir, parent);
   if(fr) return fres2Res(fr);
   bool match = dir.obj.fs == volume && dir.obj.sclust == cluster;
   fr = f_closedir(&dir);
   if(fr) return fres2Res(fr);
   if(match) return RES_FR_LOCKED;
   size_t n = strlen(parent);
   while(n > 6 && parent[n-1] == '/') parent[--n] = 0;
   if(n <= 6) break;
   char *slash = strrchr(parent, '/'); slash[1] = 0;
  }
 }
 return RES_OK;
}

/* f_utime itself does not participate in FatFs sharing locks. Check the exact
 * object through an exclusive non-truncating open, or directory ancestors,
 * under this serialized ARM9 owner before changing metadata. */
/* Direct STOR owns a FatFs writer lock through final sync/close. Validate a
 * restart offset after acquiring it; never extend a file on a stale SIZE. */
Result fOpenUpload(FHandle *handle, const char *path, u32 offset)
{
 Result res=fOpen(handle,path,FA_WRITE|(offset?FA_OPEN_EXISTING:FA_CREATE_ALWAYS));
 if(res)return res;
 if(offset>fSize(*handle))res=RES_FR_INVALID_PARAMETER;
 else if(offset)res=fLseek(*handle,offset);
 if(res){Result closed=fClose(*handle);return closed?closed:res;}
 return RES_OK;
}
Result fTruncate(FHandle handle)
{
 if(!isFileHandleValid(handle))return RES_FR_INVALID_OBJECT;
 return fres2Res(f_truncate(&g_fsState.fTable[handle]));
}
Result fUtime(const char *path, u32 timestamp)
{
 if(!path || strlen(path)>=FS_TRACKED_PATH || !(timestamp>>16))return RES_INVALID_ARG;
 FILINFO info;Result res=fStat(path,&info);
 if(res)return res;
 if(info.fattrib & AM_DIR){res=ancestorBusy(path);if(res)return res;}
 else {
  FHandle h;res=fOpen(&h,path,FA_WRITE|FA_OPEN_EXISTING);if(res)return res;
  res=fClose(h);if(res)return res;
 }
 memset(&info,0,sizeof(info));info.fdate=timestamp>>16;info.ftime=timestamp&0xffff;
 return fres2Res(f_utime(path,&info)); /* Includes sync_fs; never claim early success. */
}

Result fRename(const char *const old, const char *const _new)
{
 Result res = ancestorBusy(old);
 if(res) return res;
 FILINFO info;
 res = fStat(old, &info);
 if(res) return res;
 if(info.fattrib & AM_DIR) {
  DIR source;
  FRESULT fr = f_opendir(&source, old);
  if(fr) return fres2Res(fr);
  DWORD cluster = source.obj.sclust;
  FATFS *volume = source.obj.fs;
  fr = f_closedir(&source);
  if(fr) return fres2Res(fr);
  /* FatFs leaves the prohibition on moving a directory into itself to its
   * caller. Resolve destination ancestors, including aliases, before writing. */
  char parent[FS_TRACKED_PATH];
  if(strlen(_new) >= sizeof(parent) || strncmp(_new, "sdmc:/", 6)) return RES_INVALID_ARG;
  strcpy(parent, _new);
  char *slash = strrchr(parent, '/'); slash[1] = 0;
  for(;;) {
   DIR dir;
   fr = f_opendir(&dir, parent);
   if(fr) return fres2Res(fr);
   bool match = dir.obj.fs == volume && dir.obj.sclust == cluster;
   fr = f_closedir(&dir);
   if(fr) return fres2Res(fr);
   if(match) return RES_FR_DENIED;
   size_t n = strlen(parent);
   while(n > 6 && parent[n-1] == '/') parent[--n] = 0;
   if(n <= 6) break;
   slash = strrchr(parent, '/'); slash[1] = 0;
  }
 }
 return fres2Res(f_rename(old, _new));
}

Result fUnlink(const char *const path)
{
 Result res = ancestorBusy(path);
 return res ? res : fres2Res(f_unlink(path));
}

Result fRemove(const char *path, bool directory)
{
 FILINFO info;
 Result res = fStat(path, &info);
 if(res) return res;
 if(!!(info.fattrib & AM_DIR) != directory) return RES_FR_DENIED;
 return fUnlink(path); // FatFs refuses nonempty directories, never recursive.
}

Result fReplace(const char *temporary, const char *destination, const char *backup)
{
 FILINFO info;
 Result res = fStat(destination, &info);
 if(res == RES_FR_NO_FILE) return fRename(temporary, destination);
 if(res) return res;
 if(info.fattrib & AM_DIR) return RES_FR_DENIED;
 res = fStat(backup, &info);
 if(!res) return RES_FR_EXIST; // Never adopt/delete an existing backup.
 if(res != RES_FR_NO_FILE) return res;
 res = fRename(destination, backup); // FF_FS_LOCK also rejects open readers.
 if(res) return res; // An I/O error may be ambiguous: retain every name.
 res = fRename(temporary, destination);
 if(res) {
  /* Restore the old name only when the new name is definitely absent.
   * If inspection or rollback fails, retain both owned files for recovery. */
  if(fStat(destination, &info) == RES_FR_NO_FILE) (void)fRename(backup, destination);
  return res;
 }
 return fUnlink(backup); // A cleanup error is reported, never fake success.
}

void fsDeinit(void)
{
	for(u32 i = 0; i < FS_MAX_FILES; i++)  fClose(i);
	for(u32 i = 0; i < FS_MAX_DIRS; i++) fCloseDir(i);
	for(u32 i = 0; i < FS_MAX_DRIVES; i++) fUnmount(i);

	// TODO: Deinit drives.
}