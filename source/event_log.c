/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "event_log.h"
#include "storage_timeout.h"
#include <stdio.h>
#include <string.h>

// Byte ring headers use explicit byte copies: entries may straddle the end and
// need not have native alignment. Stored size includes header and final LF.
static void ring_copy_out(const EventLog *log,
                          size_t position,
                          void *out,
                          size_t bytes) {
  size_t first = log->capacity - position;
  if (first > bytes) {
    first = bytes;
  }
  memcpy(out, log->buffer + position, first);
  memcpy((char *)out + first, log->buffer, bytes - first);
}

static void ring_copy_in(EventLog *log,
                         size_t position,
                         const void *in,
                         size_t bytes) {
  size_t first = log->capacity - position;
  if (first > bytes) {
    first = bytes;
  }
  memcpy(log->buffer + position, in, first);
  memcpy(log->buffer, (const char *)in + first, bytes - first);
}

static size_t read_record_header(const EventLog *log,
                                 size_t position,
                                 uint32_t *flags) {
  uint32_t header[2];
  ring_copy_out(log, position, header, sizeof(header));
  *flags = header[1];
  return header[0];
}

#define LOG_FORCED 0x100u
// Keep record metadata separate from LogLevel: devkitARM uses one-byte enums,
// which cannot retain the forced-visibility bit used by manual diagnostics.
static bool record_visible(const EventLog *log, uint32_t flags) {
  return (flags & LOG_FORCED) || flags <= (uint32_t)log->level;
}

static char ring_char_at(const EventLog *log, size_t pos) {
  return log->buffer[pos % log->capacity];
}

// A display truncation marker may cut through a UTF-8 sequence. Pad only
// the retained leading bytes, keeping both replay UTF-8 and row sizes valid.
static void pad_utf8_cut(EventLog *log, size_t start, size_t cut) {
  size_t first = cut;
  while (first > start &&
         ((unsigned char)ring_char_at(log, first) & 0xc0) == 0x80) {
    --first;
  }
  for (size_t i = first; i < cut; ++i) {
    log->buffer[i % log->capacity] = ' ';
  }
}

static size_t record_rows(size_t record_bytes, size_t columns) {
  return record_bytes > 1 ? (record_bytes - 1 + columns - 1) / columns : 1;
}

const char *event_log_level_name(LogLevel level) {
  static const char *names[] = {"ERROR", "WARN", "INFO", "DEBUG"};
  return (unsigned)level <= LOG_DEBUG ? names[level] : "ERROR";
}

void event_log_init(EventLog *log, uint64_t ms, char *buffer, size_t capacity) {
  memset(log, 0, sizeof(*log));
  log->buffer = buffer;
  log->capacity = capacity;
  log->level = log->file_level = LOG_INFO;
  log->ms = ms;
  log->initialized = buffer && capacity >= LOG_SCROLLBACK_MIN &&
                     capacity <= LOG_SCROLLBACK_MAX;
}

void event_log_time(EventLog *log, uint64_t ms) {
  if (log && ms >= log->ms) {
    log->ms = ms;
  }
}

void event_log_levels(EventLog *log, LogLevel display, LogLevel file) {
  if (log && (unsigned)display <= LOG_DEBUG && (unsigned)file <= LOG_DEBUG) {
    log->level = display;
    log->file_level = file;
  }
}

void event_log_level(EventLog *log, LogLevel level) {
  event_log_levels(log, level, level);
}

void event_log_display_tags(EventLog *log, bool shown) {
  if (log) {
    log->display_tags_hidden = !shown;
  }
}

enum {
  kTagBytes = 3
};  // "[E]", "[W]", "[I]" or "[D]".

static char level_letter(uint32_t flags) {
  return "EWID"[flags & 3u];
}

static bool file_active(const EventLog *log) {
  const LogFile *file_log = log->file;
  return file_log && file_log->enabled && !file_log->failed &&
         !file_log->finished && !file_log->closing;
}

bool event_log_enabled(const EventLog *log, LogLevel level) {
  return log && log->initialized && (unsigned)level <= LOG_DEBUG &&
         (log->diagnostics_forced || level <= log->level ||
          (file_active(log) && level <= log->file_level));
}

static size_t reserve_record(EventLog *log,
                             size_t record_bytes,
                             uint32_t flags) {
  // Reject impossible reservations before eviction. SIZE_MAX cannot be a ring
  // offset; callers must leave ownership unchanged or continue with file only.
  if (record_bytes < LOG_HEADER || record_bytes > log->capacity) {
    return SIZE_MAX;
  }
  while (log->capacity - log->used < record_bytes) {
    uint32_t ignored;
    size_t oldest_bytes = read_record_header(log, log->start, &ignored);
    log->start = (log->start + oldest_bytes) % log->capacity;
    log->used -= oldest_bytes;
  }
  size_t position = log->end;
  uint32_t header[2] = {(uint32_t)record_bytes, flags};
  ring_copy_in(log, position, header, sizeof(header));
  return position;
}

static void commit_record(EventLog *log, size_t position, size_t record_bytes) {
  log->end = (position + record_bytes) % log->capacity;
  log->used += record_bytes;
  ++log->next;
  log->rows_added += record_rows(record_bytes - LOG_HEADER, LOG_COLUMNS);
}

bool event_log_resize(EventLog *log, char *buffer, size_t capacity) {
  if (!buffer || buffer == log->buffer || capacity < LOG_SCROLLBACK_MIN ||
      capacity > LOG_SCROLLBACK_MAX || log->emitting) {
    return false;
  }
  EventLog replacement;
  event_log_init(&replacement, log->ms, buffer, capacity);
  replacement.level = log->level;
  replacement.file_level = log->file_level;
  replacement.display_tags_hidden = log->display_tags_hidden;
  for (size_t position = log->start, remaining = log->used; remaining;) {
    uint32_t level;
    size_t record_bytes = read_record_header(log, position, &level);
    if (record_visible(log, level)) {
      size_t keep = record_bytes < capacity ? record_bytes : capacity,
             destination = reserve_record(&replacement, keep, level);
      if (destination == SIZE_MAX) {
        return false;
      }
      for (size_t i = LOG_HEADER; i < keep; ++i) {
        replacement.buffer[(destination + i) % capacity] =
            ring_char_at(log, position + i);
      }
      if (keep < record_bytes) {
        pad_utf8_cut(
            &replacement, destination + LOG_HEADER, destination + keep - 1);
        replacement.buffer[(destination + keep - 1) % capacity] = '\n';
        ++replacement.truncated;
      }
      commit_record(&replacement, destination, keep);
    }
    position = (position + record_bytes) % log->capacity;
    remaining -= record_bytes;
  }
  replacement.next = log->next + 1;
  replacement.file = log->file;
  replacement.truncated += log->truncated;
  *log = replacement;
  return true;
}

static void fail_file_log(LogFile *, const char *, int);
static void report_failure(LogFile *);
static void file_bytes(LogFile *file_log, const char *data, size_t bytes) {
  if (!file_log || !file_log->enabled || file_log->failed ||
      file_log->finished || file_log->closing) {
    return;
  }
  if (file_log->log->diagnostics) {
    if (file_log->log->diagnostic_file_dropped) {
      return;
    }
    // Reserve room for a visible file marker, even if a snapshot overfills the
    // queue while the filesystem is busy. Normal events retain backpressure.
    size_t available =
        LOG_QUEUE - (size_t)(file_log->queued - file_log->cursor);
    if (available < bytes + LOG_BATCH) {
      char marker[128];
      int length = snprintf(marker,
                            sizeof(marker),
                            "\n[%06llu.%03u][W] logger: Diagnostic file output "
                            "truncated (queue full)\n",
                            (unsigned long long)(file_log->log->ms / 1000),
                            (unsigned)(file_log->log->ms % 1000));
      file_log->log->diagnostic_file_dropped = true;
      if (length > 0 && (size_t)length < sizeof(marker) &&
          available >= (size_t)length) {
        for (int i = 0; i < length; ++i) {
          file_log->queue[file_log->queued++ % LOG_QUEUE] = marker[i];
        }
      }
      return;
    }
  }
  while (bytes) {
    size_t available =
        LOG_QUEUE - (size_t)(file_log->queued - file_log->cursor);
    if (!available) {
      if (!file_log->io.drain || !file_log->io.drain(file_log->io.ctx)) {
        fail_file_log(file_log, "file queue backpressure", -3);
        return;
      }
      if (file_log->failed || file_log->finished) {
        return;
      }
      continue;
    }
    size_t position = (size_t)(file_log->queued % LOG_QUEUE),
           chunk_bytes = LOG_QUEUE - position;
    if (chunk_bytes > available) {
      chunk_bytes = available;
    }
    if (chunk_bytes > bytes) {
      chunk_bytes = bytes;
    }
    memcpy(file_log->queue + position, data, chunk_bytes);
    file_log->queued += chunk_bytes;
    data += chunk_bytes;
    bytes -= chunk_bytes;
  }
}

typedef struct {
  EventLog *log;
  uint32_t flags;
  size_t pos;
  size_t kept;
  bool screen;
  bool file;
  bool active;
  bool overflow;
  bool needs_prefix;
  char last;
  const char *prefix;
  size_t prefix_size;
  size_t tag_at;  // Offset of the level tag in the prefix, after the stamp.
} Writer;

static void append_screen_char(Writer *writer, char character) {
  EventLog *log = writer->log;
  if (!writer->active) {
    writer->pos = reserve_record(log, LOG_HEADER, writer->flags);
    if (writer->pos == SIZE_MAX) {
      writer->screen = false;
      return;
    }
    writer->kept = 0;
    writer->overflow = false;
    writer->active = true;
    log->used += LOG_HEADER;
    log->end = (writer->pos + LOG_HEADER) % log->capacity;
  }
  if (log->used == log->capacity && log->start != writer->pos) {
    uint32_t ignored;
    size_t oldest_bytes = read_record_header(log, log->start, &ignored);
    log->start = (log->start + oldest_bytes) % log->capacity;
    log->used -= oldest_bytes;
  }
  if (log->used < log->capacity) {
    log->buffer[log->end] = character;
    log->end = (log->end + 1) % log->capacity;
    ++log->used;
    ++writer->kept;
  } else {
    writer->overflow = true;
  }
  if (character == '\n') {
    if (writer->overflow) {
      const char marker[] = " [display truncated]\n";
      size_t cut =
          writer->pos + LOG_HEADER + writer->kept - (sizeof(marker) - 1);
      pad_utf8_cut(log, writer->pos + LOG_HEADER, cut);
      ring_copy_in(log, cut % log->capacity, marker, sizeof(marker) - 1);
      ++log->truncated;
    }
    uint32_t header[2] = {(uint32_t)(writer->kept + LOG_HEADER), writer->flags};
    ring_copy_in(log, writer->pos, header, sizeof(header));
    ++log->next;
    log->rows_added += record_rows(writer->kept, LOG_COLUMNS);
    writer->active = false;
  }
}

static int output_raw(void *ctx, const char *data, int n) {
  Writer *writer = ctx;
  EventLog *log = writer->log;
  char clean[256];
  for (int i = 0; i < n;) {
    size_t take = (size_t)(n - i);
    if (take > sizeof(clean)) {
      take = sizeof(clean);
    }
    for (size_t j = 0; j < take; ++j) {
      unsigned char c = (unsigned char)data[i + j];
      clean[j] = (c == '\n' || (c >= 32 && c != 127)) ? (char)c : '?';
      if (writer->screen) {
        append_screen_char(writer, clean[j]);
      }
    }
    if (writer->file) {
      file_bytes(log->file, clean, take);
    }
    writer->last = clean[take - 1];
    i += (int)take;
  }
  return n;
}

// Start a line with its timestamp, level tag and component. With display
// tags hidden the tag reaches the file only: the display record already
// carries its level in its header, and the row is colored from that.
static void output_prefix(Writer *writer) {
  if (!writer->log->display_tags_hidden ||
      writer->tag_at + kTagBytes > writer->prefix_size) {
    output_raw(writer, writer->prefix, (int)writer->prefix_size);
    return;
  }
  const char *tag = writer->prefix + writer->tag_at;
  output_raw(writer, writer->prefix, (int)writer->tag_at);
  // A failed display reservation may have switched the screen sink off.
  bool screen = writer->screen;
  writer->screen = false;
  output_raw(writer, tag, kTagBytes);
  writer->screen = screen;
  output_raw(writer,
             tag + kTagBytes,
             (int)(writer->prefix_size - writer->tag_at - kTagBytes));
}

static int output(void *ctx, const char *data, int n) {
  Writer *writer = ctx;
  for (int i = 0; i < n;) {
    if (writer->needs_prefix) {
      output_prefix(writer);
      writer->needs_prefix = false;
    }
    int end = i;
    while (end < n && data[end] != '\n') {
      ++end;
    }
    if (end < n) {
      ++end;
    }
    output_raw(writer, data + i, end - i);
    writer->needs_prefix = data[end - 1] == '\n';
    i = end;
  }
  return n;
}

#if defined(__linux__) || defined(__NEWLIB__)
static ssize_t cookie_output(void *ctx, const char *data, size_t n) {
  size_t done = 0;
  while (done < n) {
    size_t k = n - done;
    if (k > 256) {
      k = 256;
    }
    output(ctx, data + done, (int)k);
    done += k;
  }
  return (ssize_t)n;
}

#endif
static void formatter_failure(EventLog *log) {
  char msg[128];
  int stamp = snprintf(msg,
                       sizeof(msg),
                       "[%06llu.%03u]",
                       (unsigned long long)(log->ms / 1000),
                       (unsigned)(log->ms % 1000));
  if (stamp < 0 || (size_t)stamp >= sizeof(msg)) {
    return;
  }
  int rest = snprintf(msg + stamp,
                      sizeof(msg) - (size_t)stamp,
                      "[E] logger: formatter unavailable\n");
  if (rest < 0 || (size_t)rest >= sizeof(msg) - (size_t)stamp) {
    return;
  }
  size_t n = (size_t)stamp + (size_t)rest;
  // As for ordinary entries, the display record may leave the tag out.
  size_t skip = log->display_tags_hidden ? kTagBytes : 0,
         pos = reserve_record(log, n - skip + LOG_HEADER, LOG_ERROR);
  if (pos != SIZE_MAX) {
    size_t payload = pos + LOG_HEADER;
    ring_copy_in(log,
                 payload % log->capacity,
                 msg,
                 (size_t)stamp + (skip ? 0 : n - (size_t)stamp));
    if (skip) {
      ring_copy_in(log,
                   (payload + (size_t)stamp) % log->capacity,
                   msg + stamp + skip,
                   n - (size_t)stamp - skip);
    }
    commit_record(log, pos, n - skip + LOG_HEADER);
  }
  file_bytes(log->file, msg, n);
  if (log->file) {
    log->file->urgent_through = log->file->queued;
  }
}

void event_log_v(EventLog *log,
                 LogLevel level,
                 const char *component,
                 const char *fmt,
                 va_list ap) {
  if (!event_log_enabled(log, level) || log->emitting) {
    return;
  }
  char prefix[80];
  int prefix_length = snprintf(prefix,
                               sizeof(prefix),
                               "[%06llu.%03u][%c] %.16s: ",
                               (unsigned long long)(log->ms / 1000),
                               (unsigned)(log->ms % 1000),
                               "EWID"[level],
                               component);
  if (prefix_length < 0 || (size_t)prefix_length >= sizeof(prefix)) {
    return;
  }
  // The stamp grows past twelve bytes after a million seconds of uptime, so
  // find the tag rather than assuming where it starts.
  const char *stamp_end = memchr(prefix, ']', (size_t)prefix_length);
  Writer writer = {
      .log = log,
      .flags = (uint32_t)level | (log->diagnostics_forced ? LOG_FORCED : 0),
      .screen = log->diagnostics_forced || level <= log->level,
      .file = file_active(log) &&
              (log->diagnostics_forced || level <= log->file_level),
      .needs_prefix = true,
      .prefix = prefix,
      .prefix_size = (size_t)prefix_length,
      .tag_at =
          stamp_end ? (size_t)(stamp_end - prefix) + 1 : (size_t)prefix_length};
#if defined(__linux__) || defined(__NEWLIB__)
  cookie_io_functions_t io = {.write = cookie_output};
  FILE *stream = fopencookie(&writer, "w", io);
#else
  FILE *stream = funopen(&writer, NULL, output, NULL, NULL);
#endif
  if (!stream) {
    log->emitting = true;
    formatter_failure(log);
    log->emitting = false;
    return;
  }
  char stream_buffer[256];
  setvbuf(stream, stream_buffer, _IOFBF, sizeof(stream_buffer));
  log->emitting = true;
  int result = vfprintf(stream, fmt, ap);
  int flushed = fflush(stream);
  fclose(stream);
  if (writer.last != '\n') {
    output(&writer, "\n", 1);
  }
  if (log->file && level == LOG_ERROR) {
    log->file->urgent_through = log->file->queued;
  }
  log->emitting = false;
  if (result < 0 || flushed) {
    log->emitting = true;
    formatter_failure(log);
    log->emitting = false;
  }
  if (log->file) {
    report_failure(log->file);
  }
}

bool event_log_diagnostics_begin(EventLog *log, bool force) {
  if (!log || !log->initialized || log->emitting || log->diagnostics) {
    return false;
  }
  log->diagnostics = true;
  log->diagnostics_forced = force;
  log->diagnostic_file_dropped = false;
  return true;
}

void event_log_diagnostics_end(EventLog *log) {
  log->diagnostics = false;
  log->diagnostics_forced = false;
}

bool event_log_diagnostic_request(LogDiagnosticTrigger *trigger,
                                  bool pressed,
                                  uint32_t now) {
  bool edge = pressed && !trigger->held;
  trigger->held = pressed;
  if (!edge || (trigger->emitted && (uint32_t)(now - trigger->last) < 5000)) {
    return false;
  }
  trigger->emitted = true;
  trigger->last = now;
  return true;
}

void event_log(EventLog *log,
               LogLevel level,
               const char *component,
               const char *fmt,
               ...) {
  va_list ap;
  va_start(ap, fmt);
  event_log_v(log, level, component, fmt, ap);
  va_end(ap);
}

size_t event_log_rows(const EventLog *log, size_t columns) {
  if (!log->initialized || !columns) {
    return 0;
  }
  size_t rows = 0;
  for (size_t position = log->start, remaining = log->used; remaining;) {
    uint32_t level;
    size_t record_bytes = read_record_header(log, position, &level);
    if (record_visible(log, level)) {
      rows += record_rows(record_bytes - LOG_HEADER, columns);
    }
    position = (position + record_bytes) % log->capacity;
    remaining -= record_bytes;
  }
  return rows;
}

void event_log_view(const EventLog *log,
                    size_t offset,
                    size_t rows,
                    size_t cols,
                    char *out,
                    size_t stride) {
  event_log_view_levels(log, offset, rows, cols, out, stride, NULL);
}

void event_log_view_levels(const EventLog *log,
                           size_t offset,
                           size_t rows,
                           size_t cols,
                           char *out,
                           size_t stride,
                           LogLevel *levels) {
  if (!cols || stride <= cols) {
    return;
  }
  for (size_t i = 0; i < rows; ++i) {
    memset(out + i * stride, ' ', cols);
    out[i * stride + cols] = 0;
    if (levels) {
      levels[i] = LOG_INFO;
    }
  }
  size_t total = event_log_rows(log, cols);
  if (offset > total) {
    offset = total;
  }
  size_t end = total - offset, start = end > rows ? end - rows : 0,
         pad = rows - (end - start), row = 0;
  for (size_t pos = log->start, left = log->used; left;) {
    uint32_t level;
    size_t n = read_record_header(log, pos, &level);
    if (record_visible(log, level)) {
      size_t count = record_rows(n - LOG_HEADER, cols),
             from = start > row ? start - row : 0,
             to = end > row ? end - row : 0;
      if (to > count) {
        to = count;
      }
      for (size_t r = from; r < to; ++r) {
        size_t off = r * cols, take = n - LOG_HEADER - 1 - off;
        if (take > cols) {
          take = cols;
        }
        char *line = out + (pad + row + r - start) * stride;
        if (levels) {
          levels[pad + row + r - start] = (LogLevel)(level & 3u);
        }
        ring_copy_out(
            log, (pos + LOG_HEADER + off) % log->capacity, line, take);
        for (size_t k = 0; k < take; ++k) {
          if ((unsigned char)line[k] >= 127) {
            line[k] = '?';
          }
        }
      }
      row += count;
    }
    pos = (pos + n) % log->capacity;
    left -= n;
  }
}

// Where a display record left its level tag out: directly after the
// timestamp, when a space rather than "[" follows it. SIZE_MAX when the tag
// is present or the record does not begin with a timestamp.
static size_t missing_tag_offset(const EventLog *log,
                                 size_t position,
                                 size_t record_bytes) {
  size_t payload = record_bytes - LOG_HEADER, start = position + LOG_HEADER;
  if (!payload || ring_char_at(log, start) != '[') {
    return SIZE_MAX;
  }
  for (size_t i = 1; i + 1 < payload && i < 32; ++i) {
    if (ring_char_at(log, start + i) == ']') {
      return ring_char_at(log, start + i + 1) == ' ' ? i + 1 : SIZE_MAX;
    }
  }
  return SIZE_MAX;
}

static void fail_file_log(LogFile *file_log, const char *where, int result) {
  file_log->failed = true;
  file_log->closing = true;
  file_log->error_where = where;
  file_log->error_result = result;
  file_log->report_error = true;
  report_failure(file_log);
}

static void report_failure(LogFile *file_log) {
  if (file_log->report_error && !file_log->log->emitting) {
    file_log->report_error = false;
    event_log(
        file_log->log,
        LOG_ERROR,
        "log file",
        "%s failed (result %d); SD logging stopped, screen remains active",
        file_log->error_where,
        file_log->error_result);
  }
}

void log_file_init(LogFile *file_log,
                   EventLog *log,
                   const LogIo *io,
                   bool enabled,
                   uint32_t now) {
  memset(file_log, 0, sizeof(*file_log));
  file_log->log = log;
  file_log->io = *io;
  file_log->enabled = enabled;
  file_log->last_sync = file_log->last_write = now;
  log->file = file_log;
  // Replay retained early-boot entries once, before attaching normal producers.
  for (size_t pos = log->start, left = log->used; enabled && left;) {
    uint32_t level;
    size_t n = read_record_header(log, pos, &level);
    if ((level & LOG_FORCED) ||
        (level & ~LOG_FORCED) <= (uint32_t)log->file_level) {
      size_t tag_at = missing_tag_offset(log, pos, n);
      for (size_t i = LOG_HEADER; i < n; ++i) {
        if (i - LOG_HEADER == tag_at) {
          const char tag[kTagBytes] = {'[', level_letter(level), ']'};
          file_bytes(file_log, tag, sizeof(tag));
        }
        char c = ring_char_at(log, pos + i);
        file_bytes(file_log, &c, 1);
      }
    }
    if (level == LOG_ERROR) {
      file_log->urgent_through = file_log->queued;
    }
    pos = (pos + n) % log->capacity;
    left -= n;
  }
}

bool log_file_rotate_config(LogFile *file_log,
                            size_t bytes,
                            unsigned count,
                            const char *identity) {
  if (file_log->pending || file_log->opened || bytes < LOG_FILE_MIN_BYTES ||
      bytes > LOG_FILE_MAX_BYTES || !count || count > LOG_FILE_MAX_COUNT ||
      !identity || strlen(identity) > 80) {
    return false;
  }
  file_log->max_bytes = bytes;
  file_log->keep_files = count;
  file_log->identity = identity;
  file_log->phase = 1;
  return true;
}

void log_file_finish(LogFile *file_log) {
  file_log->closing = true;
}

bool log_file_idle(const LogFile *file_log) {
  return !file_log->pending;
}

// No filesystem mutation until every occupied slot has a recognized header.
// On restart, gaps from an interrupted rename chain are accepted.
static bool rotation_op(LogFile *file_log, LogOp *op) {
  if (file_log->phase == 1) {
    if (file_log->scan < LOG_FILE_MAX_COUNT) {
      file_log->slot = file_log->scan;
      *op = LOG_CHECK;
      return true;
    }
    file_log->phase = 2;
    file_log->scan = LOG_FILE_MAX_COUNT;
  }
  if (file_log->phase == 2) {
    while (file_log->scan >= file_log->keep_files) {
      unsigned slot = file_log->scan - 1;
      if (file_log->present & (UINT32_C(1) << slot)) {
        file_log->slot = slot;
        *op = LOG_REMOVE;
        return true;
      }
      --file_log->scan;
    }
    file_log->phase = 3;
    file_log->rename_slot = (int)file_log->keep_files - 2;
  }
  if (file_log->phase == 3) {
    while (file_log->rename_slot >= 0) {
      if (file_log->present & (UINT32_C(1) << file_log->rename_slot)) {
        file_log->slot = (unsigned)file_log->rename_slot;
        *op = LOG_RENAME;
        return true;
      }
      --file_log->rename_slot;
    }
    file_log->phase = 0;
    file_log->slot = 0;
    file_log->bytes = 0;
    file_log->header_written = false;
    file_log->header_sync = false;
    ++file_log->rotations;
  }
  return false;
}

void log_file_tick(LogFile *file_log, uint32_t now, bool flush) {
  report_failure(file_log);
  if (!file_log->enabled || file_log->finished) {
    return;
  }
  if (file_log->pending) {
    int error = 0;
    size_t n = 0;
    if (!file_log->io.poll(file_log->io.ctx, &error, &n)) {
      uint32_t budget = file_log->op == LOG_REMOVE ? STORAGE_CHAIN_TIMEOUT_MS
                                                   : STORAGE_SHORT_TIMEOUT_MS;
      if ((uint32_t)(now - file_log->start) >= budget) {
        file_log->io.timeout(file_log->io.ctx);
      }
      return;
    }
    file_log->pending = false;
    if (file_log->op == LOG_CHECK || file_log->op == LOG_REMOVE ||
        file_log->op == LOG_RENAME) {
      if (error || (file_log->op == LOG_CHECK && n > 1)) {
        fail_file_log(file_log, "rotation", error ? error : -4);
        file_log->finished = true;
        return;
      }
      uint32_t bit = UINT32_C(1) << file_log->slot;
      if (file_log->op == LOG_CHECK) {
        if (n) {
          file_log->present |= bit;
        } else {
          file_log->present &= ~bit;
        }
        ++file_log->scan;
      } else if (file_log->op == LOG_REMOVE) {
        file_log->present &= ~bit;
        --file_log->scan;
      } else {
        file_log->present = (file_log->present & ~bit) | (bit << 1);
        --file_log->rename_slot;
      }
    } else if (file_log->op == LOG_OPEN) {
      if (!file_log->keep_files && error == file_log->io.exists &&
          ++file_log->slot < 1000) {
        return;
      }
      if (error) {
        fail_file_log(file_log, "create", error);
        file_log->finished = true;
        return;
      }
      file_log->opened = true;
      file_log->dirty = true;
    } else if (file_log->op == LOG_WRITE || file_log->op == LOG_HEADER_WRITE) {
      if (error || n != file_log->batch_size) {
        fail_file_log(file_log, "write", error ? error : -1);
      } else {
        file_log->bytes += n;
        file_log->last_write = now;
        file_log->dirty = true;
        if (file_log->op == LOG_HEADER_WRITE) {
          file_log->header_written = true;
          file_log->header_sync = true;
        } else {
          file_log->cursor = file_log->next_cursor;
        }
      }
    } else if (file_log->op == LOG_SYNC) {
      if (error) {
        fail_file_log(file_log, "sync", error);
      } else {
        file_log->dirty = false;
        file_log->header_sync = false;
        file_log->last_sync = now;
        file_log->synced_cursor = file_log->sync_cursor;
      }
    } else {
      if (error) {
        fail_file_log(file_log, "close", error);
      }
      file_log->opened = false;
      if (file_log->rotate_close && !file_log->failed) {
        file_log->rotate_close = false;
        if (file_log->next_keep) {
          file_log->keep_files = file_log->next_keep;
          file_log->max_bytes = file_log->next_limit;
          file_log->next_keep = 0;
        }
        file_log->phase = 1;
        file_log->scan = 0;
        file_log->present = 0;
      } else {
        file_log->finished = true;
        if (!error && !file_log->failed) {
          event_log(file_log->log,
                    LOG_DEBUG,
                    "log file",
                    "Closed successfully (%lu bytes)",
                    (unsigned long)file_log->bytes);
        }
        return;
      }
    }
  }
  LogOp op;
  size_t size = 0;
  if (file_log->failed) {
    if (!file_log->opened) {
      file_log->finished = true;
      return;
    }
    op = LOG_CLOSE;
  } else if (file_log->phase && rotation_op(file_log, &op)) {
  } else if (!file_log->opened) {
    op = LOG_OPEN;
  } else if (file_log->keep_files && !file_log->header_written) {
    int n = snprintf(file_log->batch,
                     sizeof(file_log->batch),
                     LOG_FILE_MAGIC "# build=%s\n",
                     file_log->identity);
    if (n < 0 || (size_t)n >= sizeof(file_log->batch)) {
      fail_file_log(file_log, "header", -4);
      return;
    }
    size = (size_t)n;
    op = LOG_HEADER_WRITE;
  } else if (file_log->header_sync) {
    op = LOG_SYNC;
    file_log->sync_cursor = file_log->cursor;
  } else {
    bool urgent = file_log->urgent_through > file_log->synced_cursor;
    size = (size_t)(file_log->queued - file_log->cursor);
    if (size > sizeof(file_log->batch)) {
      size = sizeof(file_log->batch);
    }
    size_t limit = file_log->keep_files ? file_log->max_bytes : LOG_FILE_LIMIT;
    if (file_log->next_keep ||
        (file_log->keep_files && size && file_log->bytes >= limit)) {
      size = 0;
      if (file_log->dirty) {
        op = LOG_SYNC;
        file_log->sync_cursor = file_log->cursor;
      } else {
        op = LOG_CLOSE;
        file_log->rotate_close = true;
      }
    } else {
      if (file_log->keep_files && size > limit - file_log->bytes) {
        size = limit - file_log->bytes;
      }
      for (size_t i = 0; i < size; ++i) {
        file_log->batch[i] =
            file_log->queue[(file_log->cursor + i) % LOG_QUEUE];
      }
      uint64_t cursor = file_log->cursor + size;
      if (size && size > limit - file_log->bytes) {
        fail_file_log(file_log, "FAT file-size limit", -2);
        op = LOG_CLOSE;
        size = 0;
      } else if (file_log->dirty &&
                 ((urgent && file_log->cursor >= file_log->urgent_through) ||
                  ((file_log->closing || flush) && !size) ||
                  (uint32_t)(now - file_log->last_sync) >= 5000)) {
        op = LOG_SYNC;
        size = 0;
        file_log->sync_cursor = file_log->cursor;
      } else if (size &&
                 (urgent || flush || file_log->closing || size >= LOG_BATCH ||
                  (uint32_t)(now - file_log->last_write) >= 2000)) {
        op = LOG_WRITE;
        file_log->next_cursor = cursor;
      } else if (file_log->closing && !size) {
        op = LOG_CLOSE;
        size = 0;
      } else {
        return;
      }
    }
  }
  if (file_log->io.begin(
          file_log->io.ctx, op, file_log->slot, file_log->batch, size)) {
    file_log->op = op;
    file_log->batch_size = size;
    file_log->pending = true;
    file_log->start = now;
  }
}
