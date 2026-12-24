/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#define LOG_COLUMNS 66u
#define LOG_ROWS 22u
#define LOG_HEADER 8u
// Each of 22 separate full-width lines needs its newline and record header.
#define LOG_SCROLLBACK_MIN (LOG_ROWS * (LOG_COLUMNS + 1u + LOG_HEADER))
#define LOG_SCROLLBACK_DEFAULT (192u * 1024u)
#define LOG_SCROLLBACK_MAX (8u * 1024u * 1024u)
#define LOG_BATCH 1024u
// A full debug radio snapshot can exceed 2 MiB after text formatting. Keep
// enough FIFO space for it plus ordinary diagnostics without blocking on SD.
// All translation units must use the build's common radio-trace setting.
#if defined(FIRMFTP_RADIO_TRACE) && FIRMFTP_RADIO_TRACE
#define LOG_QUEUE (3u * 1024u * 1024u)
#else
#define LOG_QUEUE (64u * 1024u)
#endif
#define LOG_FILE_DEFAULT_BYTES (1024u * 1024u)
#define LOG_FILE_MIN_BYTES 4096u
#define LOG_FILE_MAX_BYTES (16u * 1024u * 1024u)
#define LOG_FILE_DEFAULT_COUNT 8u
#define LOG_FILE_MAX_COUNT 32u
#define LOG_FILE_MAGIC "# firmftp log v1\n"
// FAT file-size ceiling, not a scrollback limit.
#define LOG_FILE_LIMIT UINT32_MAX
typedef enum {
  LOG_ERROR,
  LOG_WARN,
  LOG_INFO,
  LOG_DEBUG
} LogLevel;

typedef struct LogFile LogFile;
typedef struct {
  char *buffer;
  size_t capacity;
  size_t start;
  size_t end;
  size_t used;
  uint64_t next;
  uint64_t ms;
  uint64_t rows_added;
  LogLevel level;
  LogLevel file_level;
  uint32_t truncated;
  bool initialized;
  bool emitting;
  bool diagnostics;
  bool diagnostics_forced;
  bool diagnostic_file_dropped;
  // Display records omit the "[I]"-style tag; see event_log_display_tags().
  bool display_tags_hidden;
  LogFile *file;
} EventLog;

/**
 * Initialize display scrollback in caller-owned storage, retained until resize.
 * Capacity is in bytes, including record headers and newline delimiters. Valid
 * capacities are LOG_SCROLLBACK_MIN through LOG_SCROLLBACK_MAX. An invalid
 * buffer leaves the logger disabled. Calls belong to application context.
 */
void event_log_init(EventLog *log, uint64_t ms, char *buffer, size_t capacity);

/**
 * Copy retained entries into a distinct buffer, evicting oldest entries to fit.
 * On true the caller may release the old buffer; on false ownership is
 * unchanged. Never resize while formatting an entry.
 */
bool event_log_resize(EventLog *log, char *buffer, size_t capacity);
void event_log_level(EventLog *log, LogLevel level);
void event_log_levels(EventLog *log, LogLevel display, LogLevel file);

/**
 * Choose whether display records carry the "[E]", "[W]", "[I]" or "[D]" tag
 * after the timestamp. Hidden, a viewer colors each row by the level that
 * event_log_view_levels() reports instead, and three more columns hold text.
 * The file sink always receives the tag, including for early entries replayed
 * from the display ring. Choose before the first entry; records already
 * retained keep the form they were stored in. Tags are shown by default.
 */
void event_log_display_tags(EventLog *log, bool shown);

/** True when at least one enabled sink accepts this level. */
bool event_log_enabled(const EventLog *log, LogLevel level);
void event_log_time(EventLog *log, uint64_t ms);

/**
 * Format into independently filtered display and file sinks without IRQ use.
 * Display eviction/truncation cannot shorten file output. Ordinary file output
 * applies bounded backpressure through LogIo; diagnostic snapshots are best
 * effort. ERROR marks queued bytes for urgent write/sync by the file owner.
 */
void event_log(EventLog *log,
               LogLevel level,
               const char *component,
               const char *fmt,
               ...) __attribute__((format(printf, 4, 5)));
void event_log_v(EventLog *log,
                 LogLevel level,
                 const char *component,
                 const char *fmt,
                 va_list ap);
// Snapshots never wait for FIFO space; only an explicit request forces levels.
bool event_log_diagnostics_begin(EventLog *log, bool force);
void event_log_diagnostics_end(EventLog *log);
typedef struct {
  bool held;
  bool emitted;
  uint32_t last;
} LogDiagnosticTrigger;

bool event_log_diagnostic_request(LogDiagnosticTrigger *trigger,
                                  bool pressed,
                                  uint32_t now);
const char *event_log_level_name(LogLevel level);
size_t event_log_rows(const EventLog *log, size_t columns);

/**
 * Render wrapped rows without mutating the ring. Offset is measured in display
 * rows back from the newest visible row, not in records; zero follows the tail.
 * Each output row has `stride`
 * bytes including its terminating NUL; stride must exceed cols.
 */
void event_log_view(const EventLog *log,
                    size_t offset,
                    size_t rows,
                    size_t cols,
                    char *out,
                    size_t stride);

/**
 * As event_log_view(), also reporting the level of the entry each row belongs
 * to, so every row of a wrapped entry shares it. `levels` holds `rows` values;
 * rows left blank report LOG_INFO.
 */
void event_log_view_levels(const EventLog *log,
                           size_t offset,
                           size_t rows,
                           size_t cols,
                           char *out,
                           size_t stride,
                           LogLevel *levels);
typedef enum {
  LOG_OPEN,
  LOG_WRITE,
  LOG_SYNC,
  LOG_CLOSE,
  LOG_CHECK,
  LOG_REMOVE,
  LOG_RENAME,
  LOG_HEADER_WRITE
} LogOp;

typedef struct {
  void *ctx;
  bool (*begin)(void *, LogOp, unsigned, const char *, size_t);
  bool (*poll)(void *, int *, size_t *);
  void (*timeout)(void *);
  int exists;
  // Called only from the application context if the independent file FIFO
  // fills. Must advance its owner safely; no event producers or recursive
  // formatter.
  bool (*drain)(void *);
} LogIo;

// Absolute stream positions distinguish enqueued, written and synced bytes;
// modulo LOG_QUEUE is used only when indexing storage. A completed write can
// reclaim FIFO space without implying that its contents are durable on SD.
struct LogFile {
  EventLog *log;
  LogIo io;
  uint64_t queued;
  uint64_t cursor;
  uint64_t next_cursor;
  uint64_t synced_cursor;
  uint64_t sync_cursor;
  uint64_t urgent_through;
  uint32_t start;
  uint32_t last_write;
  uint32_t last_sync;
  size_t bytes;
  size_t batch_size;
  unsigned slot;
  LogOp op;
  bool enabled;
  bool opened;
  bool pending;
  bool dirty;
  bool closing;
  bool failed;
  bool finished;
  bool report_error;
  const char *error_where;
  int error_result;
  // Rotation uses a fixed 32-slot namespace; slot 0 is newest.
  const char *identity;
  size_t max_bytes;
  unsigned keep_files;
  // Publish a replacement rotation policy only between rotation chains.
  unsigned next_keep;
  size_t next_limit;
  unsigned phase;
  unsigned scan;
  uint32_t present;
  uint32_t rotations;
  int rename_slot;
  bool rotate_close;
  bool header_written;
  bool header_sync;
  char queue[LOG_QUEUE];
  char batch[LOG_BATCH];
};

void log_file_init(LogFile *file_log,
                   EventLog *log,
                   const LogIo *io,
                   bool enabled,
                   uint32_t now);
bool log_file_rotate_config(LogFile *file_log,
                            size_t bytes,
                            unsigned count,
                            const char *identity);

/** Request flush, sync and close; keep ticking until finished or failed. */
void log_file_finish(LogFile *file_log);
bool log_file_idle(const LogFile *file_log);

/**
 * Advance one file-owner state machine using monotonic milliseconds.
 * `flush` bypasses batching delays; ERROR urgency also forces write and sync.
 * The caller must keep polling an accepted asynchronous operation to
 * completion.
 */
void log_file_tick(LogFile *file_log, uint32_t now, bool flush);
