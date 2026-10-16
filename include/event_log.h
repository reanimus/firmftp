/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#define LOG_COLUMNS 66u
#define LOG_ROWS 22u
#define LOG_HEADER 8u
/* Each of 22 separate full-width lines needs its newline and record header. */
#define LOG_SCROLLBACK_MIN (LOG_ROWS*(LOG_COLUMNS+1u+LOG_HEADER))
#define LOG_SCROLLBACK_DEFAULT (192u*1024u)
#define LOG_SCROLLBACK_MAX (8u*1024u*1024u)
#define LOG_BATCH 1024u
#define LOG_QUEUE (64u*1024u)
#define LOG_FILE_DEFAULT_BYTES (1024u*1024u)
#define LOG_FILE_MIN_BYTES 4096u
#define LOG_FILE_MAX_BYTES (16u*1024u*1024u)
#define LOG_FILE_DEFAULT_COUNT 8u
#define LOG_FILE_MAX_COUNT 32u
#define LOG_FILE_MAGIC "# firmftp log v1\n"
#define LOG_FILE_LIMIT UINT32_MAX /* FAT file-size ceiling, not a scrollback limit. */
typedef enum { LOG_ERROR,LOG_WARN,LOG_INFO,LOG_DEBUG } LogLevel;
typedef struct LogFile LogFile;
typedef struct {
 char *buffer;size_t capacity,start,end,used;
 uint64_t next,ms,rows_added;
 LogLevel level,file_level;uint32_t truncated;bool initialized,emitting,diagnostics,diagnostics_forced,diagnostic_file_dropped;
 LogFile *file;
} EventLog;
void event_log_init(EventLog *,uint64_t,char *,size_t);
bool event_log_resize(EventLog *,char *,size_t);
void event_log_level(EventLog *,LogLevel);
void event_log_levels(EventLog *,LogLevel display,LogLevel file);
bool event_log_enabled(const EventLog *,LogLevel);
void event_log_time(EventLog *,uint64_t);
void event_log(EventLog *,LogLevel,const char *,const char *,...) __attribute__((format(printf,4,5)));
void event_log_v(EventLog *,LogLevel,const char *,const char *,va_list);
/* Snapshots never wait for FIFO space; only an explicit request forces levels. */
bool event_log_diagnostics_begin(EventLog *,bool force);
void event_log_diagnostics_end(EventLog *);
typedef struct {bool held,emitted;uint32_t last;} LogDiagnosticTrigger;
bool event_log_diagnostic_request(LogDiagnosticTrigger *,bool pressed,uint32_t now_ms);
const char *event_log_level_name(LogLevel);
size_t event_log_rows(const EventLog *,size_t columns);
void event_log_view(const EventLog *,size_t offset,size_t rows,size_t columns,char *out,size_t stride);
typedef enum { LOG_OPEN,LOG_WRITE,LOG_SYNC,LOG_CLOSE,LOG_CHECK,LOG_REMOVE,LOG_RENAME,LOG_HEADER_WRITE } LogOp;
typedef struct {
 void *ctx;
 bool (*begin)(void *,LogOp,unsigned,const char *,size_t);
 bool (*poll)(void *,int *,size_t *);
 void (*timeout)(void *);
 int exists;
 /* Called only from the application context if the independent file FIFO fills.
  * Must advance its owner safely; no event producers or recursive formatter. */
 bool (*drain)(void *);
} LogIo;
struct LogFile {
 EventLog *log;LogIo io;
 uint64_t queued,cursor,next_cursor,synced_cursor,sync_cursor,urgent_through;
 uint32_t start,last_write,last_sync;
 size_t bytes,batch_size;unsigned slot;LogOp op;
 bool enabled,opened,pending,dirty,closing,failed,finished,report_error;
 const char *error_where;int error_result;
 /* Rotation uses a fixed 32-slot namespace; slot 0 is newest. */
 const char *identity;size_t max_bytes;unsigned keep_files,phase,scan;
 uint32_t present,rotations;int rename_slot;
 bool rotate_close,header_written,header_sync;
 char queue[LOG_QUEUE],batch[LOG_BATCH];
};
void log_file_init(LogFile *,EventLog *,const LogIo *,bool,uint32_t);
bool log_file_rotate_config(LogFile *,size_t,unsigned,const char *);
void log_file_finish(LogFile *);
bool log_file_idle(const LogFile *);
void log_file_tick(LogFile *,uint32_t,bool flush);
