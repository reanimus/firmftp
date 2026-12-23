/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "digest.h"
#include "settings.h"
#include "timezone.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Bounded application session capacity.
#define FTP_MAX_SESSIONS 32u
#define FTP_PATH 1024
// 255 UTF-16 code units: at most 765 UTF-8 bytes plus NUL.
#define FTP_NAME 766
// Includes NUL; canonical sd:/directory/ spelling.
#define FTP_ROOT_MAX 112u
#define FTP_LINE (FTP_PATH + 64)
#define FTP_CHUNK 1024

/** Per-server settings; the owner retains these until every session drains. */
typedef struct {
  char user[33];
  char password[65];
  char root[FTP_ROOT_MAX];
  // Empty disables discovery; otherwise a single DNS label without .local.
  char mdns_hostname[64];
  uint16_t port;
  uint16_t first;
  uint16_t last;
  uint16_t sessions;
  bool memory;
  bool writes;
  bool unlocked;
  bool always_writable;  // Explicit write_protect=0; survives restart/recovery.
  bool direct_uploads;
  int timezone_offset_minutes;
  char timezone[64];
  const TimeZone *zone;  // Borrowed native view; retained until sessions drain.
} FtpConfig;

typedef enum {
  FTP_FS_NONE,
  FTP_STAT,
  FTP_OPEN,
  FTP_READ,
  FTP_CLOSE,
  FTP_DIROPEN,
  FTP_DIRNEXT,
  FTP_DIRCLOSE,
  FTP_UPLOAD_CREATE,
  FTP_UPLOAD_WRITE,
  FTP_UPLOAD_SYNC,
  FTP_UPLOAD_PUBLISH,
  FTP_UPLOAD_DROP,
  FTP_MKDIR,
  FTP_DELETE,
  FTP_RMDIR,
  FTP_RENAME,
  FTP_SEEK,
  FTP_SOURCE_OPEN,
  FTP_SOURCE_READ,
  FTP_SOURCE_CLOSE,
  FTP_SET_TIME,
  FTP_DIRECT_OPEN,
  FTP_UPLOAD_TRUNCATE
} FtpOp;

#define FTP_UPLOAD_MISSING (-2)
#define FTP_UPLOAD_EXISTS (-3)
#define FTP_FS_DENIED (-4)
#define FTP_FS_BUSY (-5)
#define FTP_UPLOAD_RANGE (-6)
#define FTP_UPLOAD_MAX_FILE UINT32_MAX
typedef struct {
  int error;
  uint32_t size;
  uint32_t bytes;
  bool directory;
  bool end;
  bool has_time;
  bool read_only;
  bool has_clock;
  int64_t modified;
  int64_t observed_at;
  char name[FTP_NAME];
  uint8_t data[FTP_CHUNK];
} FtpFsResult;

/**
 * Transport and storage callbacks for one session, in application context only.
 *
 * Send callbacks copy all bytes on true and none on false; TCP acknowledgement
 * arrives separately. Storage callbacks copy paths and upload bytes before
 * accepting a job. Only one job may be outstanding per session. `poll`
 * publishes one completion, then returns false until another job completes.
 *
 * A socket abort does not cancel an accepted storage job or release its
 * buffers. Continue ticking until cleanup has drained jobs and closed all
 * handles. Each read returns at most FTP_CHUNK bytes; each directory step
 * returns one entry. The owner retains callback contexts throughout that
 * lifetime. No IRQ calls.
 */
typedef struct {
  void *ctx;
  void *fs_ctx;
  bool (*begin)(void *, FtpOp, const char *);
  bool (*poll)(void *, FtpFsResult *);
  bool (*control)(void *, const void *, size_t);
  bool (*data)(void *, const void *, size_t);
  uint16_t (*listen)(void *, uint16_t, uint16_t);
  void (*unlisten)(void *);
  bool (*close_data)(void *, bool abort);
  // Upload jobs copy final/temp paths and <=1024 bytes before returning true.
  // CREATE is exclusive; PUBLISH stages replacement with rollback/preserved
  // backup. DROP is permitted only for a temp created by this live session.
  // Poll drains all jobs, including failures; failed PUBLISH is ambiguous,
  // never auto-delete.
  bool (*upload)(
      void *, FtpOp, const char *, const char *, const uint8_t *, size_t);
  // Copies canonical paths; one serialized metadata job. RENAME never replaces
  // an existing target. DELETE/RMDIR must enforce object type atomically.
  bool (*manage)(void *, FtpOp, const char *, const char *);
  // Optional download-resume adapter. NULL rejects nonzero REST/RETR promptly;
  // false from a supplied callback means not accepted yet, so retry is allowed.
  bool (*seek)(void *, uint32_t);
  bool (*set_time)(void *, const char *, uint32_t fat_time);
  // Exclusive writer; nonzero offset must fit the file while its lock is held.
  bool (*open_upload)(void *, const char *, uint32_t offset);
  // Optional shared-storage backpressure signal. Pending jobs always suspend
  // this session's inactivity clocks; this also covers waiting for another
  // owner's job. An idle session keeps its normal idle/passive deadlines.
  bool (*storage_busy)(void *);
  // Optional storage authorization snapshot for one accepted mutating command.
  // true is issued only while globally unlocked; false follows completion/
  // cleanup or session reset. No I/O or recursive protocol work in this
  // callback. Relocking blocks new commands, but must not revoke this
  // operation's cleanup.
  void (*write_authorization)(void *, bool authorized);
} FtpIo;

typedef struct {
  uint32_t sessions;
  uint32_t logins;
  uint32_t login_failures;
  uint32_t commands;
  uint32_t malformed;
  uint32_t transfers;
  uint32_t aborts;
  uint32_t fs_errors;
  uint64_t file_read;
  uint64_t queued;
  uint64_t acked;
  uint64_t received;
  uint64_t written;
  uint64_t synced;
  uint64_t prefix_copied;
  uint32_t io_errors;
  uint32_t uploads;
  uint32_t retained_temps;
  uint32_t rx_refused;
  uint32_t rx_retries;
  uint32_t rx_buffer_high;
  uint32_t write_jobs;
  uint64_t write_ms;
  uint32_t max_fs_ms;
  uint32_t skipped_entries;
  bool running;
  bool session;
  bool authenticated;
  bool transferring;
  bool stopped;
} FtpResult;

typedef enum {
  FTP_IDLE,
  FTP_CWD_STAT,
  FTP_SIZE_STAT,
  FTP_RETR_STAT,
  FTP_RETR_OPEN,
  FTP_LIST_STAT,
  FTP_LIST_OPEN,
  FTP_FILE_READ,
  FTP_LIST_READ,
  FTP_FINISH,
  FTP_CLEANUP,
  FTP_UPLOAD_CHECK,
  FTP_UPLOAD_CREATING,
  FTP_UPLOAD_RECEIVING,
  FTP_UPLOAD_SYNCING,
  FTP_UPLOAD_CLOSING,
  FTP_UPLOAD_PUBLISHING,
  FTP_UPLOAD_FINISHED,
  FTP_RENAME_FROM,
  FTP_MANAGE,
  FTP_MDTM_STAT,
  FTP_MLST_STAT,
  FTP_RETR_SEEK,
  FTP_PREFIX_OPEN,
  FTP_PREFIX_READ,
  FTP_PREFIX_WRITE,
  FTP_PREFIX_CLOSE,
  FTP_MFMT,
  FTP_DIRECT_CREATING,
  FTP_UPLOAD_TRUNCATING,
  FTP_UPLOAD_CHECKPOINT,
  FTP_HASH_STAT,
  FTP_HASH_OPEN,
  FTP_HASH_READ,
  FTP_HASH_CLOSE
} FtpState;

// Bounded application event queue. Producers only copy metadata; consumers may
// format/write after returning from network callbacks. No command/credential
// text enters events. Paths are validated virtual paths for file operations.
typedef enum {
  FTP_EVENT_CONNECTED,
  FTP_EVENT_LOGIN,
  FTP_EVENT_LOGIN_FAILED,
  FTP_EVENT_DISCONNECTED,
  FTP_EVENT_BUSY,
  FTP_EVENT_MALFORMED,
  FTP_EVENT_UPLOAD_START,
  FTP_EVENT_DOWNLOAD_START,
  FTP_EVENT_TRANSFER_DONE,
  FTP_EVENT_TRANSFER_FAILED,
  FTP_EVENT_STORAGE_ERROR,
  FTP_EVENT_SOCKET,
  FTP_EVENT_MANAGED
} FtpEventType;

typedef enum {
  FTP_TRANSFER_NONE,
  FTP_TRANSFER_UPLOAD,
  FTP_TRANSFER_DOWNLOAD,
  FTP_TRANSFER_LIST
} FtpTransfer;

typedef enum {
  FTP_SOCKET_LISTEN,
  FTP_SOCKET_ACCEPT,
  FTP_SOCKET_REJECT,
  FTP_SOCKET_DATA_ERROR,
  FTP_SOCKET_ABORT,
  FTP_SOCKET_CONTROL_FIN,
  FTP_SOCKET_CONTROL_ERROR
} FtpSocketEvent;

typedef struct {
  FtpEventType type;
  FtpTransfer transfer;
  uint64_t session;
  uint64_t bytes;
  int code;
  uint8_t peer[4];
  FtpOp failure_op;
  int failure_result;
  FtpSocketEvent socket;
  FtpState state;
  uint16_t port;
  char path[FTP_PATH];
} FtpEvent;

#define FTP_EVENT_CAPACITY 64u
// Fixed, single-line descriptions safe for protocol replies and the UI.
const char *ftp_failure_reason(int reply, FtpOp operation, int result);
bool ftp_event_pop(FtpEvent *event_record);
uint64_t ftp_event_dropped(void);
void ftp_event_busy(void);
typedef struct {
  const FtpConfig *config;
  FtpIo io;
  FtpResult result;
  uint8_t address[4];
  uint8_t peer[4];
  uint64_t event_session;
  FtpTransfer transfer_kind;
  char cwd[FTP_PATH];
  char path[FTP_PATH];
  char line[FTP_LINE];
  char reply[FTP_PATH + 256];
  char temporary[FTP_PATH];
  char rename_from[FTP_PATH];
  FtpOp management;
  bool rename_ready;
  bool rename_pending;
  uint64_t restart;
  uint32_t offset;
  uint32_t prefix_remaining;
  uint32_t fat_time;
  unsigned facts;
  bool machine_listing;
  bool listing_single;
  bool source;
  bool prefix_write;
  // A filesystem read may expand twofold in NVT ASCII. Socket sends and writes
  // stay <=FTP_CHUNK; no allocation or filesystem ABI change is needed.
  uint8_t chunk[2 * FTP_CHUNK];
  size_t command_length;
  size_t reply_length;
  size_t chunk_length;
  size_t pending_write_length;
  size_t credit;
  size_t chunk_receive_credit;
  uint64_t upload_received;
  uint64_t upload_written;
  uint64_t upload_synced;
  uint32_t sync_at;
  unsigned temp_attempts;
  bool uploading;
  bool
      direct_upload;  // Captured at STOR acceptance through completion/cleanup.
  bool append;  // APPE: the checked file size becomes this upload's offset.
  bool temp_owned;
  bool upload_eof;
  bool ascii_cr;
  uint32_t now;
  uint32_t last;
  uint32_t passive_at;
  uint32_t progress;
  uint32_t job_at;
  uint64_t transfer_id;
  uint32_t download_total;  // Binary data after REST, fixed at RETR stat.
  uint32_t remaining;
  uint64_t transfer_queued;
  uint64_t transfer_acked;
  uint16_t passive_port;
  FtpState state;
  FtpOp job;
  unsigned attempts;
  int completion;
  // First failing storage job survives cleanup; numeric diagnostics only.
  FtpOp failure_op;
  int failure_result;
  uint8_t telnet_state;
  uint16_t telnet_bytes;
  bool user_ok;
  bool binary;
  bool cr;
  bool closing;
  bool dead;
  bool connected;
  bool file;
  bool dir;
  bool listing_names;
  bool storage_pending;
  bool storage_waiting;
  bool quit_pending;
  // HASH/XSHA256: running digest of the bytes read so far from the open file.
  // Erased on completion, failure and cancellation; never logged.
  Sha256Context hash;
  uint64_t hash_bytes;
  bool hash_draft_reply;  // HASH reply format; false selects XSHA256's.
  bool hash_yield;        // Leave the shared storage slot free for one tick.
} FtpSession;

/** Validate a DNS hostname label (1..63 ASCII letters/digits/hyphens). */
bool ftp_hostname(const char *name);
bool ftp_config(const uint8_t *p, size_t n, FtpConfig *out);
bool ftp_path(const char *cwd, const char *in, char out[FTP_PATH]);
bool ftp_name(const char *p);
bool ftp_utf8(const char *text);
bool ftp_root(const char *root);
bool ftp_root_sensitive(const char *root);
bool ftp_upload_temp_name(const char *p);

/**
 * Copy a bounded prefix of incoming wire data; return bytes accepted.
 * Zero means retry after making progress. ASCII conversion may produce a
 * different number of filesystem bytes. Acceptance does not grant TCP credit.
 */
size_t ftp_upload_receive(FtpSession *session,
                          const uint8_t *data,
                          size_t length);

/** Take accumulated wire-byte credit after the corresponding storage writes. */
size_t ftp_upload_credit(FtpSession *session);
/** Mark EOF only after all adapter-buffered bytes reach the core. Later data
 * socket loss does not cancel storage completion; ABOR/control loss still can.
 */
void ftp_upload_eof(FtpSession *session);
bool ftp_upload_native_unlock(void);
/** Reject new mutations without revoking accepted operations or their buffers.
 */
void ftp_native_lock_writes(void);
/** Low-battery write lock, applied by the application owner on the MCU's
 * alarm. While set, new mutations are refused under either protection
 * setting and a local unlock is declined. Clearing it re-allows writes only
 * when protection is off; otherwise a new local unlock is needed. Accepted
 * operations are never revoked. Survives reconnects and settings reloads. */
void ftp_native_battery_lock(bool locked);
bool ftp_native_battery_locked(void);
bool ftp_upload_unlock(FtpConfig *session_config);
void ftp_init(FtpSession *session,
              const FtpConfig *session_config,
              const FtpIo *io);
bool ftp_accept(FtpSession *session, uint32_t now);
bool ftp_accept_from(FtpSession *session, uint32_t now, const uint8_t peer[4]);
void ftp_event_socket(FtpSession *session,
                      FtpSocketEvent kind,
                      int code,
                      uint16_t port);

/**
 * Consume control-stream bytes through at most one command; return bytes used.
 * The caller retains any remainder and retries after pending replies drain.
 * Partial commands remain buffered in the session across calls.
 */
size_t ftp_feed(FtpSession *session, const uint8_t *data, size_t length);

/** Advance replies, storage jobs and deadlines; `now` is monotonic ms. */
void ftp_tick(FtpSession *session, uint32_t now);
void ftp_connected(FtpSession *session);
void ftp_data_lost(FtpSession *session);
void ftp_acked(FtpSession *session, size_t bytes);
void ftp_control_lost(FtpSession *session);

/** Request shutdown; keep ticking and retain storage until session_done. */
void ftp_stop(FtpSession *session);

/** True once control replies, accepted jobs and owned handles have drained. */
bool ftp_session_done(const FtpSession *session);
// Native binding / raw lwIP. Select effective settings before radio start.
void ftp_native_workspace_init(void);
// Synchronous SD availability check; caller must serialize filesystem owners.
bool ftp_native_sd_check(void);
bool ftp_native_load(const FtpConfig *settings, bool (*cancel)(void));
bool ftp_native_memory(void);
void ftp_native_clear_credentials(void);
const FtpConfig *ftp_native_config(void);
const FtpIo *ftp_native_storage(unsigned i);
// Borrows configuration until stop has fully drained; storage adapters and
// their contexts must also remain valid during that interval. A failed start
// retains no new borrow. Result counters remain readable after drain.
bool ftp_server_start(uint32_t now,
                      const FtpConfig *session_config,
                      const FtpIo *storage);
// Start after a drained local reconfiguration, retaining this network attempt's
// counters. Ordinary network reconnects still use ftp_server_start.
bool ftp_server_restart(uint32_t now,
                        const FtpConfig *config,
                        const FtpIo *storage);
void ftp_server_tick(uint32_t now);
void ftp_server_stop(void);
bool ftp_server_drained(void);
const FtpResult *ftp_server_result(void);

// Application-only: latch an owned ARM9 result without releasing FTP buffers.
bool ftp_native_storage_yield(void);

/** Native application-context recovery check, paired with core drained state.
 * False while an accepted request is pending/uncollected or after any failed
 * native close (ARM9 retains that handle/lock). Reload must not erase this
 * evidence. Historical write/publish errors alone do not make it false. */
bool ftp_native_storage_safe(void);

/** Read-only application-context UI view of an occupied connection slot.
 * Copies only public transfer metadata, never credentials or live pointers.
 * False means this slot is not currently connected; no owner is advanced. */
typedef struct {
  uint8_t peer[4];
  bool authenticated, transferring, uploading;
  bool listing, finishing, cancelling;
  uint64_t session_id, transfer_id, bytes;
  uint32_t download_total;
  char path[FTP_PATH];
} FtpClientView;
bool ftp_server_disconnect(unsigned slot, uint64_t session_id);
bool ftp_server_client_view(unsigned slot, FtpClientView *view);

// Application context, after a successful local settings publication. Updates
// only the selected credential fields; never grants/revokes write
// authorization.
bool ftp_native_set_login(const SettingsLogin *login);
// Apply saved local policy in application context. Enabling protection relocks
// new operations; unchanged protection preserves a per-boot unlock. Accepted
// jobs retain authorization and upload mode until their owners drain.
void ftp_native_set_timezone(const SettingsValues *values,
                             const TimeZone *zone);
void ftp_native_set_policy(bool write_protect, bool direct_uploads);
// Invalidate partial USER/PASS exchanges after updating the shared credentials.
// Already authenticated sessions and accepted transfers remain authorized.
void ftp_server_credentials_changed(void);

// Caller must drain the server before changing these shared fields.
void ftp_native_set_server_settings(const SettingsValues *values);
