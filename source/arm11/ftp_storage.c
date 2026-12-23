/* SPDX-License-Identifier: GPL-3.0-only */
#include "types.h"
#include "fs.h"
#include "drivers/pxi.h"
#include "drivers/cache.h"
#include "ipc_arguments.h"
#include "ftp.h"
#include "ftp_time.h"
#include "clock_native.h"
#include "ftp_memory.h"
#include "log_native.h"
#include "platform.h"
#include "wifi_auth.h"
#include <string.h>
#include <stdio.h>
#include <strings.h>

typedef struct {
  alignas(32) char path[FTP_PATH + FTP_ROOT_MAX + 4];
  alignas(32) char temporary[FTP_PATH + FTP_ROOT_MAX + 4];
  alignas(32) char backup[FTP_PATH + FTP_ROOT_MAX + 4];
  alignas(32) FILINFO info;
  alignas(32) uint8_t data[FTP_CHUNK];
  alignas(32) uint32_t handle;
  alignas(32) uint32_t count;
  // Private ARM11 state must not share the ARM9-written count cache line.
  alignas(32) uint32_t file;
  uint32_t dir;
  uint32_t source;
  FtpOp op;
  bool completed;
  bool write_authorized;
  bool direct_upload;  // Accepted operation policy, independent of later saves.
  u32 completion;
} Storage;

static_assert(offsetof(Storage, file) >= offsetof(Storage, count) + 32,
              "IPC count line must exclude private state");
static_assert(offsetof(Storage, count) >= offsetof(Storage, handle) + 32,
              "IPC handle needs its own cache line");
// ARM9 retains a handle/lock when close fails. The portable core terminates
// that failed operation, so its drained flag alone cannot permit a reload.
// Sticky until shutdown: a later operation may have reused the ARM11 slot.
static bool close_failed;
static FTP_WORK Storage storage[FTP_MAX_SESSIONS];
static FTP_WORK FtpIo ios[FTP_MAX_SESSIONS];
// ARM9 accepts one filesystem IPC command at a time. The slot remains owned
// until its result is collected, even if its FTP connection has already closed.
// Cache-aligned IPC outputs above must never share lines with ARM11-only state.
static Storage *owner;
static bool storage_busy(void *ctx) {
  (void)ctx;
  return owner || log_native_storage_busy();
}
// One serialized application caller; no callbacks while canonicalizing.
static FTP_WORK char canonical[FTP_PATH];
static FTP_WORK FtpConfig config;
static bool workspace_initialized;
// Low-battery policy, independent of the saved protection setting. It persists
// across reconnects and reloads until the application owner releases it.
static bool battery_locked;
static void write_authorization(void *ctx, bool authorized) {
  Storage *storage_slot = ctx;
  if (authorized && (!config.writes || !config.unlocked)) {
    platform_fault("FTP_WRITE_AUTHORIZATION");
  }
  // Private ARM11 state, retained through write/sync/publication/cleanup.
  // The core clears this only after draining the accepted operation.
  storage_slot->write_authorized = authorized;
  storage_slot->direct_upload = authorized && config.direct_uploads;
}

static bool begin(void *ctx, FtpOp op, const char *path) {
  Storage *storage_slot = ctx;
  if (owner) {
    return false;
  }
  // Defense at the filesystem boundary: only canonical virtual paths resolve
  // within the SD root. FAT has no symbolic links;
  // trailing-dot/space/drive aliases are rejected by the same resolver used for
  // every operation.
  if (!ftp_path("/", path, canonical) || strcmp(path, canonical)) {
    platform_fault("FTP_PATH_INVARIANT");
  }
  snprintf(storage_slot->path, sizeof(storage_slot->path), "sdmc:%s", path);
  u32 command = 0;
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FREAD_DIR)] = {0};
  switch (op) {
    case FTP_STAT:
      command = IPC_CMD9_FSTAT;
      ipc_set_buffer(
          arguments, 0, storage_slot->path, sizeof(storage_slot->path));
      ipc_set_buffer(
          arguments, 1, &storage_slot->info, sizeof(storage_slot->info));
      break;
    case FTP_OPEN:
    case FTP_SOURCE_OPEN:
    case FTP_DIROPEN:
      command = op != FTP_DIROPEN ? IPC_CMD9_FOPEN : IPC_CMD9_FOPEN_DIR;
      ipc_set_buffer(
          arguments, 0, storage_slot->path, sizeof(storage_slot->path));
      ipc_set_buffer(arguments, 1, &storage_slot->handle, 32);
      if (op != FTP_DIROPEN) {
        ipc_set_parameter(arguments, command, 0, FA_READ | FA_OPEN_EXISTING);
      }
      break;
    case FTP_READ:
    case FTP_SOURCE_READ:
      command = IPC_CMD9_FREAD;
      ipc_set_buffer(
          arguments, 0, storage_slot->data, sizeof(storage_slot->data));
      ipc_set_buffer(arguments, 1, &storage_slot->count, 32);
      ipc_set_parameter(
          arguments,
          command,
          0,
          op == FTP_SOURCE_READ ? storage_slot->source : storage_slot->file);
      break;
    case FTP_DIRNEXT:
      command = IPC_CMD9_FREAD_DIR;
      ipc_set_buffer(
          arguments, 0, &storage_slot->info, sizeof(storage_slot->info));
      ipc_set_buffer(arguments, 1, &storage_slot->count, 32);
      ipc_set_parameter(arguments, command, 0, storage_slot->dir);
      ipc_set_parameter(arguments, command, 1, 1);
      break;
    case FTP_UPLOAD_TRUNCATE:
      command = IPC_CMD9_FTRUNCATE;
      ipc_set_parameter(arguments, command, 0, storage_slot->file);
      break;
    case FTP_UPLOAD_SYNC:
      command = IPC_CMD9_FSYNC;
      ipc_set_parameter(arguments, command, 0, storage_slot->file);
      break;
    case FTP_CLOSE:
    case FTP_SOURCE_CLOSE:
      command = IPC_CMD9_FCLOSE;
      ipc_set_parameter(
          arguments,
          command,
          0,
          op == FTP_SOURCE_CLOSE ? storage_slot->source : storage_slot->file);
      break;
    case FTP_DIRCLOSE:
      command = IPC_CMD9_FCLOSE_DIR;
      ipc_set_parameter(arguments, command, 0, storage_slot->dir);
      break;
    default:
      platform_fault("FTP_FS_OP");
  }
  storage_slot->op = op;
  storage_slot->count = 0;
  if (!PXI_beginCmd(command, arguments, FIRMFTP_IPC_WORDS(command))) {
    return false;
  }
  owner = storage_slot;
  return true;
}

static bool seek(void *ctx, uint32_t offset) {
  Storage *storage_slot = ctx;
  if (owner) {
    return false;
  }
  uint32_t args[FIRMFTP_IPC_WORDS(IPC_CMD9_FLSEEK)] = {0};
  ipc_set_parameter(args, IPC_CMD9_FLSEEK, 0, storage_slot->file);
  ipc_set_parameter(args, IPC_CMD9_FLSEEK, 1, offset);
  if (!PXI_beginCmd(
          IPC_CMD9_FLSEEK, args, FIRMFTP_IPC_WORDS(IPC_CMD9_FLSEEK))) {
    return false;
  }
  storage_slot->op = FTP_SEEK;
  owner = storage_slot;
  return true;
}

static bool upload(void *ctx,
                   FtpOp op,
                   const char *path,
                   const char *temp,
                   const uint8_t *data,
                   size_t bytes) {
  Storage *storage_slot = ctx;
  if (owner) {
    return false;
  }
  const char *leaf = strrchr(temp, '/'), *final_leaf = strrchr(path, '/');
  if (!config.writes || (!config.unlocked && !storage_slot->write_authorized) ||
      !ftp_path("/", path, canonical) || strcmp(path, canonical) ||
      bytes > FTP_CHUNK ||
      (!((storage_slot->write_authorized ? storage_slot->direct_upload
                                         : config.direct_uploads) &&
         op == FTP_UPLOAD_WRITE) &&
       (!leaf || !final_leaf || leaf - temp != final_leaf - path ||
        memcmp(temp, path, (size_t)(leaf - temp) + 1) ||
        !ftp_upload_temp_name(leaf + 1) || strlen(temp) >= FTP_PATH))) {
    platform_fault("FTP_UPLOAD_INVARIANT");
  }
  snprintf(storage_slot->path, sizeof(storage_slot->path), "sdmc:%s", path);
  snprintf(storage_slot->temporary,
           sizeof(storage_slot->temporary),
           "sdmc:%s",
           temp);
  u32 cmd = 0;
  uint32_t args[FIRMFTP_IPC_WORDS(IPC_CMD9_FREPLACE)] = {0};
  switch (op) {
    case FTP_UPLOAD_CREATE:
      cmd = IPC_CMD9_FOPEN;
      ipc_set_buffer(
          args, 0, storage_slot->temporary, sizeof(storage_slot->temporary));
      ipc_set_buffer(args, 1, &storage_slot->handle, 32);
      ipc_set_parameter(args, cmd, 0, FA_WRITE | FA_CREATE_NEW);
      break;
    case FTP_UPLOAD_WRITE:
      memcpy(storage_slot->data, data, bytes);
      cmd = IPC_CMD9_FWRITE;
      ipc_set_buffer(args, 0, storage_slot->data, bytes);
      ipc_set_buffer(args, 1, &storage_slot->count, 32);
      ipc_set_parameter(args, cmd, 0, storage_slot->file);
      break;
    case FTP_UPLOAD_PUBLISH:
      strcpy(storage_slot->backup, storage_slot->temporary);
      strrchr(storage_slot->backup, '/')[1] = 'B';
      cmd = IPC_CMD9_FREPLACE;
      ipc_set_buffer(
          args, 0, storage_slot->temporary, sizeof(storage_slot->temporary));
      ipc_set_buffer(args, 1, storage_slot->path, sizeof(storage_slot->path));
      ipc_set_buffer(
          args, 2, storage_slot->backup, sizeof(storage_slot->backup));
      break;
    case FTP_UPLOAD_DROP:
      cmd = IPC_CMD9_FUNLINK;
      ipc_set_buffer(
          args, 0, storage_slot->temporary, sizeof(storage_slot->temporary));
      break;
    default:
      platform_fault("FTP_UPLOAD_OP");
  }
  storage_slot->op = op;
  storage_slot->count = 0;
  if (!PXI_beginCmd(cmd, args, FIRMFTP_IPC_WORDS(cmd))) {
    return false;
  }
  owner = storage_slot;
  return true;
}

static bool manage(void *ctx, FtpOp op, const char *from, const char *to) {
  Storage *storage_slot = ctx;
  if (owner) {
    return false;
  }

  if (!config.writes || (!config.unlocked && !storage_slot->write_authorized) ||
      !ftp_path("/", from, canonical) || strcmp(from, canonical) ||
      !strcmp(from, "/") || !ftp_path("/", to, canonical) ||
      strcmp(to, canonical) || !strcmp(to, "/")) {
    platform_fault("FTP_MANAGE_INVARIANT");
  }
  snprintf(storage_slot->path, sizeof(storage_slot->path), "sdmc:%s", from);
  snprintf(
      storage_slot->temporary, sizeof(storage_slot->temporary), "sdmc:%s", to);
  uint32_t args[FIRMFTP_IPC_WORDS(IPC_CMD9_FRENAME)] = {0};
  ipc_set_buffer(args, 0, storage_slot->path, sizeof(storage_slot->path));
  u32 cmd;
  if (op == FTP_MKDIR) {
    cmd = IPC_CMD9_FMKDIR;
  } else if (op == FTP_DELETE || op == FTP_RMDIR) {
    cmd = IPC_CMD9_FREMOVE;
    ipc_set_parameter(args, cmd, 0, op == FTP_RMDIR);
  } else if (op == FTP_RENAME) {
    cmd = IPC_CMD9_FRENAME;
    ipc_set_buffer(
        args, 1, storage_slot->temporary, sizeof(storage_slot->temporary));
  } else {
    platform_fault("FTP_MANAGE_OP");
    return false;
  }
  storage_slot->op = op;
  if (!PXI_beginCmd(cmd, args, FIRMFTP_IPC_WORDS(cmd))) {
    return false;
  }
  owner = storage_slot;
  return true;
}

static bool open_upload(void *ctx, const char *path, uint32_t offset) {
  Storage *storage_slot = ctx;
  if (owner) {
    return false;
  }
  if (!config.writes || (!config.unlocked && !storage_slot->write_authorized) ||
      !(storage_slot->write_authorized ? storage_slot->direct_upload
                                       : config.direct_uploads) ||
      !ftp_path("/", path, canonical) || strcmp(path, canonical) ||
      !strcmp(path, "/")) {
    platform_fault("FTP_DIRECT_INVARIANT");
  }
  snprintf(storage_slot->path, sizeof(storage_slot->path), "sdmc:%s", path);
  uint32_t args[FIRMFTP_IPC_WORDS(IPC_CMD9_FUPLOAD_OPEN)] = {0};
  ipc_set_buffer(args, 0, storage_slot->path, sizeof(storage_slot->path));
  ipc_set_buffer(args, 1, &storage_slot->handle, 32);
  ipc_set_parameter(args, IPC_CMD9_FUPLOAD_OPEN, 0, offset);
  if (!PXI_beginCmd(IPC_CMD9_FUPLOAD_OPEN,
                    args,
                    FIRMFTP_IPC_WORDS(IPC_CMD9_FUPLOAD_OPEN))) {
    return false;
  }
  storage_slot->op = FTP_DIRECT_OPEN;
  owner = storage_slot;
  return true;
}

static bool set_time(void *ctx, const char *path, uint32_t timestamp) {
  Storage *storage_slot = ctx;
  if (owner) {
    return false;
  }

  if (!config.writes || (!config.unlocked && !storage_slot->write_authorized) ||
      !timestamp || !ftp_path("/", path, canonical) ||
      strcmp(path, canonical) || !strcmp(path, "/")) {
    platform_fault("FTP_TIME_INVARIANT");
  }
  snprintf(storage_slot->path, sizeof(storage_slot->path), "sdmc:%s", path);
  uint32_t args[FIRMFTP_IPC_WORDS(IPC_CMD9_FUTIME)] = {0};
  ipc_set_buffer(args, 0, storage_slot->path, sizeof(storage_slot->path));
  ipc_set_parameter(args, IPC_CMD9_FUTIME, 0, timestamp);
  if (!PXI_beginCmd(
          IPC_CMD9_FUTIME, args, FIRMFTP_IPC_WORDS(IPC_CMD9_FUTIME))) {
    return false;
  }
  storage_slot->op = FTP_SET_TIME;
  owner = storage_slot;
  return true;
}

static bool poll(void *ctx, FtpFsResult *out) {
  Storage *storage_slot = ctx;
  u32 result;
  if (owner != storage_slot) {
    return false;
  }
  if (storage_slot->completed) {
    result = storage_slot->completion;
    storage_slot->completed = false;
  } else if (!PXI_pollCmd(&result)) {
    return false;
  }
  if (result &&
      (storage_slot->op == FTP_CLOSE || storage_slot->op == FTP_SOURCE_CLOSE ||
       storage_slot->op == FTP_DIRCLOSE)) {
    close_failed = true;
  }
  memset(out, 0, sizeof(*out));
  out->error = (int)result;
  if (result == RES_FR_NO_FILE || result == RES_FR_NO_PATH) {
    out->error = FTP_UPLOAD_MISSING;
  }
  if (result == RES_FR_INVALID_PARAMETER &&
      storage_slot->op == FTP_DIRECT_OPEN) {
    out->error = FTP_UPLOAD_RANGE;
  }
  if (result == RES_FR_EXIST) {
    out->error = FTP_UPLOAD_EXISTS;
  }
  if (result == RES_FR_DENIED || result == RES_FR_INVALID_NAME ||
      result == RES_FR_WRITE_PROTECTED) {
    out->error = FTP_FS_DENIED;
  }
  if (result == RES_FR_LOCKED || result == RES_FR_TOO_MANY_OPEN_FILES) {
    out->error = FTP_FS_BUSY;
  }
  if (storage_slot->op == FTP_UPLOAD_WRITE) {
    out->bytes = storage_slot->count;
  }
  if (!result &&
      (storage_slot->op == FTP_STAT || storage_slot->op == FTP_DIRNEXT)) {
    out->read_only = !!(storage_slot->info.fattrib & AM_RDO);
    out->has_clock = clock_native_utc(&out->observed_at);
    out->has_time = ftp_zone_fat_utc(
        (uint32_t)storage_slot->info.fdate << 16 | storage_slot->info.ftime,
        config.timezone_offset_minutes,
        config.zone,
        &out->modified);
  }
  if (!result) {
    switch (storage_slot->op) {
      case FTP_STAT:
        out->size = storage_slot->info.fsize;
        out->directory = !!(storage_slot->info.fattrib & AM_DIR);
        break;
      case FTP_DIRECT_OPEN:
      case FTP_UPLOAD_CREATE:
      case FTP_OPEN:
        storage_slot->file = storage_slot->handle;
        break;
      case FTP_SOURCE_OPEN:
        storage_slot->source = storage_slot->handle;
        break;
      case FTP_DIROPEN:
        storage_slot->dir = storage_slot->handle;
        break;
      case FTP_READ:
      case FTP_SOURCE_READ:
        out->bytes = storage_slot->count;
        if (storage_slot->count <= sizeof(out->data)) {
          memcpy(out->data, storage_slot->data, storage_slot->count);
        } else {
          out->error = -1;
        }
        break;
      case FTP_DIRNEXT:
        out->end = !storage_slot->count || !storage_slot->info.fname[0];
        out->directory = !!(storage_slot->info.fattrib & AM_DIR);
        out->size = storage_slot->info.fsize;
        if (!memchr(storage_slot->info.fname,
                    0,
                    sizeof(storage_slot->info.fname)) ||
            strlen(storage_slot->info.fname) >= sizeof(out->name)) {
          out->name[0] = 0;
        } else {
          strcpy(out->name, storage_slot->info.fname);
        }
        break;
      default:
        break;
    }
  }
  storage_slot->op = FTP_FS_NONE;
  owner = NULL;
  log_native_poll();
  return true;
}

// Let a full log FIFO drain without consuming the FTP caller's result. The
// ARM9 completion stays latched and its buffers stay owned until normal poll.
bool ftp_native_storage_yield(void) {
  if (!owner || owner->completed) {
    return true;
  }
  if (!PXI_pollCmd(&owner->completion)) {
    return false;
  }
  owner->completed = true;
  return true;
}

void ftp_native_workspace_init(void) {
  extern uint8_t __ftp_work_start[], __ftp_work_end[];
  // NOLOAD needs clearing once per payload boot. On reconnect, the WPA heap
  // and lwIP pools still own allocator metadata here (and lwIP timer nodes),
  // even after all sessions are drained. Their initialized flags persist.
  if (!workspace_initialized) {
    memset(__ftp_work_start, 0, (size_t)(__ftp_work_end - __ftp_work_start));
    cleanDCacheRange(__ftp_work_start,
                     (size_t)(__ftp_work_end - __ftp_work_start));
    workspace_initialized = true;
  }
}

// Shared scratch buffers may be used only while the asynchronous owner is idle.
bool ftp_native_sd_check(void) {
  if (owner) {
    return false;
  }
  Storage *storage_slot = &storage[0];
  strcpy(storage_slot->path, "sdmc:/");
  return !fStat(storage_slot->path, &storage_slot->info) &&
         (storage_slot->info.fattrib & AM_DIR);
}

bool ftp_native_load(const FtpConfig *settings, bool (*cancel)(void)) {
  if (!ftp_native_storage_safe() || !settings || !ftp_native_sd_check()) {
    return false;
  }
  ftp_native_workspace_init();
  // Only this drained storage owner's buffers are reset for the new attempt.
  memset(storage, 0, sizeof(storage));
  cleanDCacheRange(storage, sizeof(storage));
  memset(ios, 0, sizeof(ios));
  owner = NULL;
  if (cancel && cancel()) {
    return false;
  }
  config = *settings;
  strcpy(config.root, "sd:/");
  config.unlocked = config.writes && config.always_writable && !battery_locked;
  for (unsigned i = 0; i < FTP_MAX_SESSIONS; ++i) {
    ios[i].fs_ctx = &storage[i];
    ios[i].begin = begin;
    ios[i].poll = poll;
    ios[i].upload = upload;
    ios[i].manage = manage;
    ios[i].seek = seek;
    ios[i].set_time = set_time;
    ios[i].open_upload = open_upload;
    ios[i].storage_busy = storage_busy;
    ios[i].write_authorization = write_authorization;
  }
  return true;
}

bool ftp_native_memory(void) {
  return config.memory;
}

const FtpConfig *ftp_native_config(void) {
  return &config;
}

const FtpIo *ftp_native_storage(unsigned i) {
  return i < FTP_MAX_SESSIONS ? &ios[i] : NULL;
}

void ftp_native_clear_credentials(void) {
  wifi_secret_clear(config.user, sizeof(config.user));
  wifi_secret_clear(config.password, sizeof(config.password));
}

bool ftp_upload_native_unlock(void) {
  // Charging, not a local confirmation, releases the low-battery lock.
  return !battery_locked && ftp_upload_unlock(&config);
}

void ftp_native_lock_writes(void) {
  config.unlocked = config.writes && config.always_writable && !battery_locked;
}

void ftp_native_battery_lock(bool locked) {
  battery_locked = locked;
  // Locking blocks new commands at once; accepted operations keep the
  // per-slot authorization they captured. Releasing restores only the
  // always-writable policy: with protection on, a fresh local unlock is
  // required, as after network recovery.
  ftp_native_lock_writes();
}

bool ftp_native_battery_locked(void) {
  return battery_locked;
}

bool ftp_native_storage_safe(void) {
  return !owner && !close_failed;
}

bool ftp_native_set_login(const SettingsLogin *login) {
  if (!settings_login_valid(login)) {
    return false;
  }
  if (login->fields & SETTINGS_USERNAME) {
    wifi_secret_clear(config.user, sizeof(config.user));
    memcpy(config.user, login->username, sizeof(config.user));
  }
  if (login->fields & SETTINGS_PASSWORD) {
    wifi_secret_clear(config.password, sizeof(config.password));
    memcpy(config.password, login->password, sizeof(config.password));
  }
  return true;
}

void ftp_native_set_timezone(const SettingsValues *values,
                             const TimeZone *zone) {
  config.zone = zone;
  config.timezone_offset_minutes = values->timezone_offset_minutes;
  memcpy(config.timezone, values->timezone, sizeof(config.timezone));
}
void ftp_native_set_policy(bool write_protect, bool direct_uploads) {
  bool always_writable = !write_protect;
  if (!config.writes || config.always_writable != always_writable) {
    // GUI policy supersedes legacy read-only configurations. Turning protection
    // on always requires a fresh local unlock; unrelated saves do not relock.
    config.writes = true;
    config.always_writable = always_writable;
    config.unlocked = always_writable && !battery_locked;
  }
  config.direct_uploads = direct_uploads;
}

void ftp_native_set_server_settings(const SettingsValues *values) {
  config.port = values->port;
  config.first = values->passive_first;
  config.last = values->passive_last;
  config.sessions = values->max_sessions;
  snprintf(config.mdns_hostname,
           sizeof(config.mdns_hostname),
           "%s",
           values->mdns_hostname);
}
