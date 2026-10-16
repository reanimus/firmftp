/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define FTP_MAX_SESSIONS 32u /* Bounded application session capacity. */
#define FTP_PATH 1024
#define FTP_NAME 766 /* 255 UTF-16 code units, at most 765 UTF-8 bytes plus NUL. */
#define FTP_ROOT_MAX 112 /* Includes NUL; canonical sd:/directory/ spelling. */
#define FTP_LINE (FTP_PATH+64)
#define FTP_CHUNK 1024
/* Application context only. One job per session; one directory, destination and resume-source file. Caller retains
 * config and callbacks until stop finishes. No heap or callbacks from IRQ.
 * send functions COPY all bytes on true, none on false. ACK is a separate event.
 * Filesystem begin copies its path; poll publishes one completion then returns
 * idle. A job cannot be cancelled/reused before completion. Max read1024/entry1.
 * Socket abort may precede FS completion; stop drains job and closes handles. */
typedef struct { char user[33],password[65],root[FTP_ROOT_MAX]; uint16_t port,first,last,sessions; bool memory,writes,unlocked,direct_uploads; int timezone_offset_minutes; } FtpConfig;
typedef enum { FTP_FS_NONE,FTP_STAT,FTP_OPEN,FTP_READ,FTP_CLOSE,FTP_DIROPEN,FTP_DIRNEXT,FTP_DIRCLOSE,
 FTP_UPLOAD_CREATE,FTP_UPLOAD_WRITE,FTP_UPLOAD_SYNC,FTP_UPLOAD_PUBLISH,FTP_UPLOAD_DROP,FTP_MKDIR,FTP_DELETE,FTP_RMDIR,FTP_RENAME,FTP_SEEK,FTP_SOURCE_OPEN,FTP_SOURCE_READ,FTP_SOURCE_CLOSE,FTP_SET_TIME,FTP_DIRECT_OPEN,FTP_UPLOAD_TRUNCATE } FtpOp;
#define FTP_UPLOAD_MISSING (-2)
#define FTP_UPLOAD_EXISTS (-3)
#define FTP_FS_DENIED (-4)
#define FTP_FS_BUSY (-5)
#define FTP_UPLOAD_RANGE (-6)
#define FTP_UPLOAD_MAX_FILE UINT32_MAX
typedef struct { int error; uint32_t size,bytes; bool directory,end,has_time,read_only,has_clock; int64_t modified,observed_at; char name[FTP_NAME]; uint8_t data[FTP_CHUNK]; } FtpFsResult;
typedef struct {
 void *ctx,*fs_ctx;
 bool (*begin)(void *,FtpOp,const char *);
 bool (*poll)(void *,FtpFsResult *);
 bool (*control)(void *,const void *,size_t);
 bool (*data)(void *,const void *,size_t);
 uint16_t (*listen)(void *,uint16_t,uint16_t);
 void (*unlisten)(void *);
 bool (*close_data)(void *,bool abort);
 /* Upload jobs copy final/temp paths and <=1024 bytes before returning true.
  * CREATE is exclusive; PUBLISH stages replacement with rollback/preserved backup.
  * DROP is permitted only for a temp created by this live session. Poll drains
  * all jobs, including failures; failed PUBLISH is ambiguous, never auto-delete. */
 bool (*upload)(void *,FtpOp,const char *,const char *,const uint8_t *,size_t);
 /* Copies canonical paths; one serialized metadata job. RENAME never replaces
  * an existing target. DELETE/RMDIR must enforce object type atomically. */
 bool (*manage)(void *,FtpOp,const char *,const char *);
 bool (*seek)(void *,uint32_t);
 bool (*set_time)(void *,const char *,uint32_t fat_time);
 /* Exclusive writer; nonzero offset must fit the file while its lock is held. */
 bool (*open_upload)(void *,const char *,uint32_t offset);
} FtpIo;
typedef struct {
 uint32_t sessions,logins,login_failures,commands,malformed,transfers,aborts,fs_errors;
 uint64_t file_read,queued,acked,received,written,synced,prefix_copied;
 uint32_t io_errors,uploads,retained_temps,rx_refused,rx_retries,rx_buffer_high,write_jobs;
 uint64_t write_ms;
 uint32_t max_fs_ms,skipped_entries;
 bool running,session,authenticated,transferring,stopped;
} FtpResult;
typedef enum { FTP_IDLE,FTP_CWD_STAT,FTP_SIZE_STAT,FTP_RETR_STAT,FTP_RETR_OPEN,
 FTP_LIST_STAT,FTP_LIST_OPEN,FTP_FILE_READ,FTP_LIST_READ,FTP_FINISH,FTP_CLEANUP,
 FTP_UPLOAD_CHECK,FTP_UPLOAD_CREATING,FTP_UPLOAD_RECEIVING,FTP_UPLOAD_SYNCING,FTP_UPLOAD_CLOSING,FTP_UPLOAD_PUBLISHING,FTP_UPLOAD_FINISHED,FTP_RENAME_FROM,FTP_MANAGE,FTP_MDTM_STAT,FTP_MLST_STAT,FTP_RETR_SEEK,FTP_PREFIX_OPEN,FTP_PREFIX_READ,FTP_PREFIX_WRITE,FTP_PREFIX_CLOSE,FTP_MFMT,FTP_DIRECT_CREATING,FTP_UPLOAD_TRUNCATING,FTP_UPLOAD_CHECKPOINT } FtpState;
/* Bounded application event queue. Producers only copy metadata; consumers may
 * format/write after returning from network callbacks. No command/credential
 * text enters events. Paths are validated virtual paths for file operations. */
typedef enum { FTP_EVENT_CONNECTED,FTP_EVENT_LOGIN,FTP_EVENT_LOGIN_FAILED,
 FTP_EVENT_DISCONNECTED,FTP_EVENT_BUSY,FTP_EVENT_MALFORMED,FTP_EVENT_UPLOAD_START,
 FTP_EVENT_DOWNLOAD_START,FTP_EVENT_TRANSFER_DONE,FTP_EVENT_TRANSFER_FAILED,
 FTP_EVENT_STORAGE_ERROR,FTP_EVENT_SOCKET,FTP_EVENT_MANAGED } FtpEventType;
typedef enum { FTP_TRANSFER_NONE,FTP_TRANSFER_UPLOAD,FTP_TRANSFER_DOWNLOAD,FTP_TRANSFER_LIST } FtpTransfer;
typedef enum { FTP_SOCKET_LISTEN,FTP_SOCKET_ACCEPT,FTP_SOCKET_REJECT,FTP_SOCKET_DATA_ERROR,
 FTP_SOCKET_ABORT,FTP_SOCKET_CONTROL_FIN,FTP_SOCKET_CONTROL_ERROR } FtpSocketEvent;
typedef struct { FtpEventType type;FtpTransfer transfer;uint64_t session,bytes;int code;uint8_t peer[4];FtpSocketEvent socket;FtpState state;uint16_t port;char path[FTP_PATH]; } FtpEvent;
#define FTP_EVENT_CAPACITY 64u
bool ftp_event_pop(FtpEvent *);
uint64_t ftp_event_dropped(void);
void ftp_event_busy(void);
typedef struct {
 const FtpConfig *config; FtpIo io; FtpResult result; uint8_t address[4],peer[4];
 uint64_t event_session;FtpTransfer transfer_kind;
 char cwd[FTP_PATH],path[FTP_PATH],line[FTP_LINE],reply[FTP_PATH+256];
 char temporary[FTP_PATH],rename_from[FTP_PATH];
 FtpOp management;bool rename_ready,rename_pending;
 uint64_t restart;uint32_t offset,prefix_remaining,fat_time;
 unsigned facts;bool machine_listing,listing_single,source,prefix_write;
 /* A filesystem read may expand twofold in NVT ASCII. Socket sends and writes
  * stay <=FTP_CHUNK; no allocation or filesystem ABI change is needed. */
 uint8_t chunk[2*FTP_CHUNK];
 size_t line_n,reply_n,chunk_n,write_n,credit,chunk_credit;
 uint64_t upload_received,upload_written,upload_synced;
 uint32_t sync_at;
 unsigned temp_attempts;
 bool uploading,temp_owned,upload_eof,ascii_cr;
 uint32_t now,last,passive_at,progress,job_at,transfer_at,remaining;
 uint64_t transfer_queued,transfer_acked;
 uint16_t passive_port;
 FtpState state; FtpOp job;
 unsigned attempts; int completion;
 /* First failing storage job survives cleanup; numeric diagnostics only. */
 FtpOp failure_op;int failure_result;
 uint8_t telnet_state;uint16_t telnet_bytes;
 bool user_ok,binary,cr,closing,dead,connected,file,dir,listing_names,fs_pending,quit_pending;
} FtpSession;
bool ftp_config(const uint8_t *,size_t,FtpConfig *);
bool ftp_path(const char *cwd,const char *input,char out[FTP_PATH]);
bool ftp_name(const char *);
bool ftp_utf8(const char *);
bool ftp_root(const char *);
bool ftp_root_sensitive(const char *);
bool ftp_upload_temp_name(const char *);
size_t ftp_upload_receive(FtpSession *,const uint8_t *,size_t);
size_t ftp_upload_credit(FtpSession *);
void ftp_upload_eof(FtpSession *);
bool ftp_upload_native_unlock(void);
bool ftp_upload_unlock(FtpConfig *);
void ftp_init(FtpSession *,const FtpConfig *,const FtpIo *);
bool ftp_accept(FtpSession *,uint32_t);
bool ftp_accept_from(FtpSession *,uint32_t,const uint8_t peer[4]);
void ftp_event_socket(FtpSession *,FtpSocketEvent,int code,uint16_t port);
size_t ftp_feed(FtpSession *,const uint8_t *,size_t);
void ftp_tick(FtpSession *,uint32_t);
void ftp_connected(FtpSession *);
void ftp_data_lost(FtpSession *);
void ftp_acked(FtpSession *,size_t);
void ftp_control_lost(FtpSession *);
void ftp_stop(FtpSession *);
bool ftp_session_done(const FtpSession *);
/* Native binding / raw lwIP. select before radio start; no default credentials. */
void ftp_native_workspace_init(void);
bool ftp_native_root_check(const char *);
bool ftp_native_load(const FtpConfig *,bool (*cancel)(void));
bool ftp_native_memory(void);
void ftp_native_clear_credentials(void);
const FtpConfig *ftp_native_config(void);
const FtpIo *ftp_native_storage(unsigned);
bool ftp_server_start(uint32_t,const FtpConfig *,const FtpIo *);
void ftp_server_tick(uint32_t);
void ftp_server_stop(void);
bool ftp_server_drained(void);
const FtpResult *ftp_server_result(void);

/* Application-only: latch an owned ARM9 result without releasing FTP buffers. */
bool ftp_native_storage_yield(void);
