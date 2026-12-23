/* SPDX-License-Identifier: GPL-3.0-only */
#include "ftp.h"
#include "ftp_time.h"
#include <strings.h>
#include "ftp_memory.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

// Client inactivity budgets, not whole-service lifetimes. Accepted storage
// work pauses inactivity accounting in ftp_tick; native I/O has its own bound.
enum {
  kIdleTimeoutMs = 300000,
  kPassiveTimeoutMs = 15000,
  kTransferInactivityMs = 60000,
  kDirectUploadSyncMs = 5000,
  kLoginFailureLimit = 3,
  kTemporaryNameAttempts = 16
};

// RFC 3659 facts are selected independently for each control connection.
enum {
  kFactType = 1u << 0,
  kFactSize = 1u << 1,
  kFactModify = 1u << 2,
  kFactPerm = 1u << 3,
  kDefaultFacts = kFactType | kFactSize | kFactModify | kFactPerm
};

static FTP_WORK FtpEvent events[FTP_EVENT_CAPACITY];
// Serialized event-loop polling, never recursively entered. Keep the enlarged
// directory/result scratch off the 64 KiB ARM11 application stack.
static FTP_WORK FtpFsResult poll_result;
static unsigned event_head;
static unsigned event_count;
static uint64_t event_sequence;
static uint64_t transfer_sequence;
static uint64_t event_dropped;
static FtpEvent *enqueue_event(FtpSession *session,
                               FtpEventType type,
                               int code) {
  if (event_count == FTP_EVENT_CAPACITY) {
    ++event_dropped;
    return NULL;
  }
  FtpEvent *event_record =
      &events[(event_head + event_count++) % FTP_EVENT_CAPACITY];
  memset(event_record, 0, sizeof(*event_record));
  event_record->type = type;
  event_record->code = code;
  if (!session) {
    return event_record;
  }
  event_record->session = session->event_session;
  memcpy(event_record->peer, session->peer, 4);
  event_record->state = session->state;
  if (type == FTP_EVENT_UPLOAD_START || type == FTP_EVENT_DOWNLOAD_START ||
      type == FTP_EVENT_TRANSFER_DONE || type == FTP_EVENT_TRANSFER_FAILED ||
      type == FTP_EVENT_STORAGE_ERROR || type == FTP_EVENT_MANAGED) {
    event_record->transfer = session->transfer_kind;
    event_record->bytes = session->transfer_kind == FTP_TRANSFER_UPLOAD
                              ? session->upload_written
                              : session->transfer_acked;
    memcpy(event_record->path, session->path, sizeof(event_record->path));
    event_record->path[sizeof(event_record->path) - 1] = 0;
  }
  return event_record;
}

void ftp_event_socket(FtpSession *session,
                      FtpSocketEvent kind,
                      int code,
                      uint16_t port) {
  FtpEvent *event_record = enqueue_event(session, FTP_EVENT_SOCKET, code);
  if (event_record) {
    event_record->socket = kind;
    event_record->port = port;
  }
}

bool ftp_event_pop(FtpEvent *event_record) {
  if (!event_record || !event_count) {
    return false;
  }
  *event_record = events[event_head];
  memset(&events[event_head], 0, sizeof(*event_record));
  event_head = (event_head + 1) % FTP_EVENT_CAPACITY;
  --event_count;
  return true;
}

uint64_t ftp_event_dropped(void) {
  return event_dropped;
}

void ftp_event_busy(void) {
  enqueue_event(NULL, FTP_EVENT_BUSY, 421);
}

// Shared by all sessions; bounded, never wraps.
static uint32_t temp_sequence;
static void erase(void *buffer, size_t bytes) {
  volatile unsigned char *cursor = buffer;
  while (bytes--) {
    *cursor++ = 0;
  }
}

static void queue_reply(FtpSession *session, const char *fmt, ...) {
  if (session->dead) {
    return;
  }
  va_list ap;
  va_start(ap, fmt);
  int formatted_length =
      vsnprintf(session->reply + session->reply_length,
                sizeof(session->reply) - session->reply_length,
                fmt,
                ap);
  va_end(ap);
  if (formatted_length < 0 ||
      (size_t)formatted_length >=
          sizeof(session->reply) - session->reply_length) {
    session->dead = true;
    session->reply_length = 0;
    return;
  }
  session->reply_length += (size_t)formatted_length;
}

static void close_transfer_sockets(FtpSession *session) {
  session->io.unlisten(session->io.ctx);
  session->io.close_data(session->io.ctx, true);
  session->passive_port = 0;
  session->connected = false;
}

static void begin_transfer_cleanup(FtpSession *session, int code) {
  // Stop network activity immediately, but retain any accepted storage job.
  // FTP_CLEANUP waits for it before closing handles and reporting completion.
  close_transfer_sockets(session);
  session->storage_waiting = false;
  session->rename_ready = session->rename_pending = false;
  session->chunk_length = 0;
  session->completion = code;
  session->state = FTP_CLEANUP;
}

static bool start_storage_job(FtpSession *session, FtpOp op) {
  // A busy storage owner is normal backpressure. Retry on a later tick without
  // changing the session's pending-job identity or reusing its data buffer.
  if (session->storage_pending) {
    return false;
  }
  session->storage_waiting = true;
  if (op == FTP_UPLOAD_CREATE || op == FTP_UPLOAD_WRITE ||
      op == FTP_UPLOAD_PUBLISH || op == FTP_UPLOAD_DROP) {
    if (!session->io.upload ||
        !session->io.upload(
            session->io.fs_ctx,
            op,
            session->path,
            session->temporary,
            session->chunk,
            op == FTP_UPLOAD_WRITE ? session->chunk_length : 0)) {
      return false;
    }
    if (op == FTP_UPLOAD_WRITE) {
      session->pending_write_length = session->chunk_length;
      session->prefix_write = session->state == FTP_PREFIX_WRITE;
    }
  } else if (op == FTP_MKDIR || op == FTP_DELETE || op == FTP_RMDIR ||
             op == FTP_RENAME) {
    if (!session->io.manage ||
        !session->io.manage(
            session->io.fs_ctx,
            op,
            op == FTP_RENAME ? session->rename_from : session->path,
            session->path)) {
      return false;
    }
  } else if (op == FTP_DIRECT_OPEN) {
    if (!session->io.open_upload ||
        !session->io.open_upload(
            session->io.fs_ctx, session->path, session->offset)) {
      return false;
    }
  } else if (op == FTP_SET_TIME) {
    if (!session->io.set_time ||
        !session->io.set_time(
            session->io.fs_ctx, session->path, session->fat_time)) {
      return false;
    }
  } else if (op == FTP_SEEK) {
    if (!session->io.seek ||
        !session->io.seek(session->io.fs_ctx, session->offset)) {
      return false;
    }
  } else if (!session->io.begin(session->io.fs_ctx, op, session->path)) {
    return false; /* Shared owner busy; retry next tick. */
  }
  session->job = op;
  session->storage_waiting = false;
  session->storage_pending = true;
  session->job_at = session->now;
  return true;
}

static void write_authorization(FtpSession *session, bool authorized) {
  if (session->io.write_authorization) {
    session->io.write_authorization(session->io.fs_ctx, authorized);
  }
}

void ftp_init(FtpSession *session,
              const FtpConfig *session_config,
              const FtpIo *io) {
  memset(session, 0, sizeof(*session));
  session->config = session_config;
  session->io = *io;
  write_authorization(session, false);
  strcpy(session->cwd, "/");
  session->result.running = true;
  session->facts = kDefaultFacts;
}

bool ftp_accept(FtpSession *session, uint32_t now) {
  return ftp_accept_from(session, now, NULL);
}

bool ftp_accept_from(FtpSession *session, uint32_t now, const uint8_t peer[4]) {
  if (!session->result.running || session->result.session ||
      session->storage_pending || session->file || session->dir) {
    return false;
  }
  FtpResult previous_result = session->result;
  const FtpConfig *session_config = session->config;
  FtpIo io = session->io;
  uint8_t address[4];
  memcpy(address, session->address, 4);
  ftp_init(session, session_config, &io);
  session->result = previous_result;
  memcpy(session->address, address, 4);
  session->result.session = true;
  session->result.authenticated = false;
  session->result.transferring = false;
  if (peer) {
    memcpy(session->peer, peer, 4);
  }
  session->event_session = ++event_sequence;
  enqueue_event(session, FTP_EVENT_CONNECTED, 0);
  session->now = session->last = now;
  ++session->result.sessions;
  queue_reply(session, "220 firmftp; trusted LAN only\r\n");
  return true;
}

static bool secret_equal(const char *a, const char *b) {
  size_t an = strlen(a), bn = strlen(b);
  unsigned diff = (unsigned)(an ^ bn);
  for (size_t i = 0; i < 64; ++i) {
    diff |=
        (i < an ? (unsigned char)a[i] : 0) ^ (i < bn ? (unsigned char)b[i] : 0);
  }
  return diff == 0;
}

// These commands remain available while a storage/transfer operation is live.
// True means recognized, including a refusal at an already accepted commit.
static bool dispatch_session_control(FtpSession *session, const char *command) {
  if (!strcmp(command, "QUIT")) {
    session->quit_pending = true;
    return true;
  }
  if (!strcmp(command, "NOOP")) {
    queue_reply(session, "200 OK\r\n");
    return true;
  }
  if (!strcmp(command, "ABOR")) {
    if ((session->state == FTP_UPLOAD_PUBLISHING ||
         session->state == FTP_MANAGE || session->state == FTP_MFMT) &&
        session->storage_pending) {
      queue_reply(session, "225 Commit already in progress\r\n");
      return true;
    }
    if (session->state != FTP_IDLE) {
      ++session->result.aborts;
      begin_transfer_cleanup(session, 226);
    } else {
      close_transfer_sockets(session);
      queue_reply(session, "225 No transfer\r\n");
    }
    return true;
  }
  return false;
}

// Called only when idle, before the login gate. USER/PASS may reset an
// authenticated session; feature discovery and explicit unsupported-mode
// replies are also available before login. No command text or credentials are
// logged.
static bool dispatch_public_command(FtpSession *session,
                                    const char *command,
                                    const char *argument) {
  if (!strcmp(command, "USER")) {
    close_transfer_sockets(session);
    session->result.authenticated = false;
    session->user_ok = secret_equal(argument, session->config->user);
    strcpy(session->cwd, "/");
    queue_reply(session, "331 Password required\r\n");
    return true;
  }
  if (!strcmp(command, "PASS")) {
    bool good =
        secret_equal(argument, session->config->password) && session->user_ok;
    session->user_ok = false;
    if (good) {
      session->result.authenticated = true;
      ++session->result.logins;
      enqueue_event(session, FTP_EVENT_LOGIN, 230);
      queue_reply(session, "230 Logged in\r\n");
    } else {
      session->result.authenticated = false;
      ++session->result.login_failures;
      ++session->attempts;
      enqueue_event(session, FTP_EVENT_LOGIN_FAILED, 530);
      queue_reply(session, "530 Login failed\r\n");
      if (session->attempts >= kLoginFailureLimit) {
        session->closing = true;
      }
    }
    return true;
  }
  if (!strcmp(command, "SYST")) {
    queue_reply(session, "215 UNIX Type: L8\r\n");
    return true;
  }
  if (!strcmp(command, "FEAT")) {
    queue_reply(
        session,
        "211-Features\r\n EPSV\r\n PASV\r\n SIZE\r\n REST STREAM\r\n MDTM\r\n "
        "MFMT\r\n UTF8\r\n HASH SHA-256*;\r\n XSHA256\r\n MLST "
        "Type%s;Size%s;Modify%s;Perm%s;\r\n211 End\r\n",
        session->facts & kFactType ? "*" : "",
        session->facts & kFactSize ? "*" : "",
        session->facts & kFactModify ? "*" : "",
        session->facts & kFactPerm ? "*" : "");
    return true;
  }
  if (!strcmp(command, "AUTH") || !strcmp(command, "PBSZ") ||
      !strcmp(command, "PROT") || !strcmp(command, "PORT") ||
      !strcmp(command, "EPRT")) {
    queue_reply(session, "502 Unsupported\r\n");
    return true;
  }
  return false;
}

// Validate the timestamp/path before scheduling a serialized metadata write.
static void command_set_modified_time(FtpSession *session, char *argument) {
  if (!session->config->writes || !session->config->unlocked ||
      !session->io.set_time) {
    queue_reply(session, "550 Writes disabled or locally locked\r\n");
    return;
  }
  char *path = strchr(argument, ' ');
  int64_t utc;
  if (!path) {
    queue_reply(session, "501 Timestamp and path required\r\n");
    return;
  }
  *path++ = 0;
  if (!ftp_time_parse(argument, &utc)) {
    queue_reply(session, "501 Invalid timestamp\r\n");
    return;
  }
  session->fat_time = ftp_zone_utc_fat(
      utc, session->config->timezone_offset_minutes, session->config->zone);
  if (!session->fat_time) {
    queue_reply(session, "550 Timestamp outside FAT range\r\n");
    return;
  }
  if (!*path || !ftp_path(session->cwd, path, session->path) ||
      !strcmp(session->path, "/")) {
    queue_reply(session, "550 Invalid path or root\r\n");
    return;
  }
  close_transfer_sockets(session);
  write_authorization(session, true);
  session->state = FTP_MFMT;
  return;
}

// Update negotiated facts only after the complete option list is valid.
static void command_set_options(FtpSession *session, char *argument) {
  if (!strcasecmp(argument, "UTF8 ON")) {
    queue_reply(session, "200 UTF8 enabled\r\n");
    return;
  }
  if (!strncasecmp(argument, "MLST", 4) &&
      (!argument[4] || argument[4] == ' ')) {
    unsigned facts = 0;
    char *cursor = argument + 4;
    if (*cursor) {
      ++cursor;
    }
    while (*cursor) {
      char *end = strchr(cursor, ';');
      if (!end || end == cursor) {
        queue_reply(session, "501 Invalid MLST fact list\r\n");
        return;
      }
      *end = 0;
      if (!strcasecmp(cursor, "Type")) {
        facts |= kFactType;
      } else if (!strcasecmp(cursor, "Size")) {
        facts |= kFactSize;
      } else if (!strcasecmp(cursor, "Modify")) {
        facts |= kFactModify;
      } else if (!strcasecmp(cursor, "Perm")) {
        facts |= kFactPerm;
      }
      for (char *q = cursor; *q; ++q) {
        if (!((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') ||
              (*q >= '0' && *q <= '9') || *q == '.' || *q == '-')) {
          queue_reply(session, "501 Invalid fact\r\n");
          return;
        }
      }
      cursor = end + 1;
    }
    session->facts = facts;
    queue_reply(session,
                "200 MLST OPTS %s%s%s%s\r\n",
                facts & kFactType ? "Type;" : "",
                facts & kFactSize ? "Size;" : "",
                facts & kFactModify ? "Modify;" : "",
                facts & kFactPerm ? "Perm;" : "");
    return;
  }
  if (!strncasecmp(argument, "HASH", 4) &&
      (!argument[4] || argument[4] == ' ')) {
    // SHA-256 is the only algorithm; a query and its selection both name it.
    if (!argument[4] || !strcasecmp(argument + 5, "SHA-256")) {
      queue_reply(session, "200 SHA-256\r\n");
    } else {
      queue_reply(session,
                  "501 Unknown algorithm, current selection not changed\r\n");
    }
    return;
  }
  queue_reply(session, "501 Unsupported option\r\n");
  return;
}

// Record a one-command restart token; transfer handlers check its range.
static void command_set_restart(FtpSession *session, const char *argument) {
  if (!session->binary) {
    queue_reply(session, "504 Restart requires TYPE I or L 8\r\n");
    return;
  }
  if (!*argument) {
    queue_reply(session, "501 Restart offset required\r\n");
    return;
  }
  uint64_t value = 0;
  for (const char *cursor = argument; *cursor; ++cursor) {
    if (*cursor < '0' || *cursor > '9') {
      queue_reply(session, "501 Invalid offset\r\n");
      return;
    }
    // Saturate numeric values above the supported file range; range errors
    // belong to the subsequent transfer command, not REST syntax parsing.
    if (value <= UINT32_MAX) {
      value = value * 10 + (unsigned)(*cursor - '0');
    }
  }
  session->restart = value;
  queue_reply(session, "350 Restart position accepted\r\n");
  return;
}

// Replace the passive listener only after validating the requested address
// family.
static void command_open_passive(FtpSession *session,
                                 const char *command,
                                 const char *argument) {
  bool epsv = !strcmp(command, "EPSV");
  if (*argument && (!epsv || strcmp(argument, "1"))) {
    queue_reply(session,
                epsv ? "522 IPv4 only (1)\r\n" : "501 No argument\r\n");
    return;
  }
  close_transfer_sockets(session);
  session->passive_port = session->io.listen(
      session->io.ctx, session->config->first, session->config->last);
  session->passive_at = session->now;
  if (!session->passive_port) {
    queue_reply(session, "425 No passive port available\r\n");
  } else if (epsv) {
    queue_reply(session,
                "229 Entering Extended Passive Mode (|||%u|)\r\n",
                session->passive_port);
  } else {
    queue_reply(session,
                "227 Entering Passive Mode (%u,%u,%u,%u,%u,%u)\r\n",
                session->address[0],
                session->address[1],
                session->address[2],
                session->address[3],
                session->passive_port >> 8,
                session->passive_port & 255);
  }
  return;
}

// Invoked after idle/login gates; rename_ready is the consumed RNFR token,
// not a fresh read of session state. Unknown commands leave the session alone.
static bool dispatch_management_command(FtpSession *session,
                                        const char *command,
                                        const char *argument,
                                        bool rename_ready) {
  bool rnfr = !strcmp(command, "RNFR"), rnto = !strcmp(command, "RNTO");
  FtpOp mutation =
      !strcmp(command, "MKD") || !strcmp(command, "XMKD")   ? FTP_MKDIR
      : !strcmp(command, "RMD") || !strcmp(command, "XRMD") ? FTP_RMDIR
      : !strcmp(command, "DELE")                            ? FTP_DELETE
      : rnto                                                ? FTP_RENAME
                                                            : FTP_FS_NONE;
  if (rnfr || mutation) {
    if (!session->config->writes || !session->config->unlocked ||
        !session->io.manage) {
      queue_reply(session, "550 Writes disabled or locally locked\r\n");
      return true;
    }
    if (rnto && !rename_ready) {
      queue_reply(session, "503 RNFR required immediately before RNTO\r\n");
      return true;
    }
    if (!*argument || !ftp_path(session->cwd, argument, session->path) ||
        !strcmp(session->path, "/")) {
      queue_reply(session, "550 Invalid path or export root\r\n");
      return true;
    }
    close_transfer_sockets(session);
    if (mutation) {
      write_authorization(session, true);
    }
    session->management = mutation;
    session->rename_pending = rnfr;
    session->state = rnfr ? FTP_RENAME_FROM : FTP_MANAGE;
    return true;
  }
  return false;
}

// Idle, authenticated path commands share confinement and transfer setup.
// restart is consumed by dispatch even when this command is refused or is not
// RETR/STOR. Storage submission remains deferred to ftp_tick.
static void dispatch_path_command(FtpSession *session,
                                  const char *command,
                                  char *argument,
                                  uint64_t restart) {
  // APPE is STOR at the destination's current size: it creates a missing file
  // and ignores REST, which was already consumed for this command.
  bool append = !strcmp(command, "APPE");
  bool upload = !strcmp(command, "STOR") || append;
  if (append) {
    restart = 0;
  }
  if (upload &&
      (!session->config->writes || !session->config->unlocked ||
       !session->io.upload ||
       (session->config->direct_uploads && !session->io.open_upload))) {
    close_transfer_sockets(session);
    queue_reply(session, "550 Writes disabled or locally locked\r\n");
    return;
  }
  bool parent_directory = !strcmp(command, "CDUP") || !strcmp(command, "XCUP");
  bool change_directory =
      !strcmp(command, "CWD") || !strcmp(command, "XCWD") || parent_directory;
  bool query_size = !strcmp(command, "SIZE");
  bool download = !strcmp(command, "RETR");
  bool listing = !strcmp(command, "LIST") || !strcmp(command, "NLST") ||
                 !strcmp(command, "MLSD");
  bool query_modified_time = !strcmp(command, "MDTM");
  bool query_facts = !strcmp(command, "MLST");
  bool draft_hash = !strcmp(command, "HASH");
  bool query_hash = draft_hash || !strcmp(command, "XSHA256");
  if (!change_directory && !query_size && !download && !listing && !upload &&
      !query_modified_time && !query_facts && !query_hash) {
    queue_reply(session, "502 Unsupported command\r\n");
    return;
  }
  if (parent_directory) {
    argument = "..";
  }
  if ((!listing && !query_facts && !*argument) ||
      !ftp_path(session->cwd, argument, session->path) ||
      (upload && !strcmp(session->path, "/"))) {
    if (download || listing || upload) {
      close_transfer_sockets(session);
    }
    queue_reply(session, "550 Invalid or outside-root path\r\n");
    return;
  }
  // RFC 3659 section 4.2 permits refusing SIZE rather than scanning the file
  // to count its converted wire representation. MLST Size remains local size.
  if (query_size && !session->binary) {
    queue_reply(session, "550 Size unavailable for TYPE A; use TYPE I\r\n");
    return;
  }
  if ((download || upload) && restart > UINT32_MAX) {
    close_transfer_sockets(session);
    queue_reply(session, "554 Restart offset out of range\r\n");
    return;
  }
  // No seek adapter means this download cannot resume. It is not shared-owner
  // backpressure: waiting would retain an open file until the transfer timeout.
  // REST still applies to only this command, and ordinary downloads remain
  // valid.
  if (download && restart && !session->io.seek) {
    close_transfer_sockets(session);
    queue_reply(session, "504 Download restart unavailable\r\n");
    return;
  }
  if (change_directory) {
    session->state = FTP_CWD_STAT;
  } else if (query_size) {
    session->state = FTP_SIZE_STAT;
  } else if (query_modified_time) {
    session->state = FTP_MDTM_STAT;
  } else if (query_facts) {
    session->state = FTP_MLST_STAT;
  } else if (query_hash) {
    // The digest covers the stored bytes, as a TYPE I download would deliver
    // them, whatever representation type is selected. No data connection.
    session->hash_draft_reply = draft_hash;
    session->state = FTP_HASH_STAT;
  } else {
    if (!session->passive_port) {
      queue_reply(session, "425 Use PASV or EPSV first\r\n");
      return;
    }
    session->transfer_kind = upload     ? FTP_TRANSFER_UPLOAD
                             : download ? FTP_TRANSFER_DOWNLOAD
                                        : FTP_TRANSFER_LIST;
    session->offset = (uint32_t)restart;
    session->machine_listing = !strcmp(command, "MLSD");
    session->direct_upload = upload && session->config->direct_uploads;
    session->append = append;
    if (upload) {
      write_authorization(session, true);
    }
    session->uploading = upload;
    session->upload_eof = false;
    session->temp_owned = false;
    session->ascii_cr = false;
    session->chunk_receive_credit = 0;
    session->upload_received = session->upload_written =
        session->upload_synced = 0;
    session->sync_at = session->now;
    session->credit = 0;
    session->temp_attempts = 0;
    session->temporary[0] = 0;
    session->listing_single = false;
    // A direct append needs the current size before its exclusive open.
    session->state =
        upload ? (session->direct_upload && !append ? FTP_DIRECT_CREATING
                                                    : FTP_UPLOAD_CHECK)
               : (download ? FTP_RETR_STAT : FTP_LIST_STAT);
    session->listing_names = !strcmp(command, "NLST");
    session->result.transferring = true;
    session->transfer_queued = session->transfer_acked = 0;
    session->transfer_id = ++transfer_sequence;
    session->download_total = 0;
    session->progress = session->now;
  }
}

static void dispatch_command(FtpSession *session) {
  uint64_t restart = session->restart;
  session->restart = 0;
  bool rename_ready = session->rename_ready;
  session->rename_ready = session->rename_pending = false;
  char *argument = strchr(session->line, ' ');
  if (argument) {
    *argument++ = 0;
  } else {
    argument = session->line + strlen(session->line);
  }
  for (char *cursor = session->line; *cursor; ++cursor) {
    if (*cursor >= 'a' && *cursor <= 'z') {
      *cursor = (char)(*cursor - 'a' + 'A');
    }
    // Letters only, except that digits may follow the first character:
    // XSHA256 is a de facto command name rather than an RFC 959 one.
    bool digit = *cursor >= '0' && *cursor <= '9' && cursor != session->line;
    if ((*cursor < 'A' || *cursor > 'Z') && !digit) {
      queue_reply(session, "500 Invalid command\r\n");
      return;
    }
  }
  const char *command = session->line;
  ++session->result.commands;
  // RNTO must immediately follow a successful RNFR. Any intervening command,
  // including re-login, NOOP and malformed sequence, consumes the token.
  // QUIT is orderly, unlike ABOR/control loss. Finish the outstanding operation
  // and its terminal reply before 221; existing progress deadlines still apply.
  if (dispatch_session_control(session, command)) {
    return;
  }
  if (session->state != FTP_IDLE) {
    queue_reply(session, "450 Operation in progress\r\n");
    return;
  }
  write_authorization(session, false);
  if (dispatch_public_command(session, command, argument)) {
    return;
  }
  if (!session->result.authenticated) {
    queue_reply(session, "530 Login required\r\n");
    return;
  }
  if (!strcmp(command, "ALLO")) {
    queue_reply(session, "202 Preallocation unnecessary\r\n");
    return;
  }
  if (!strcmp(command, "MFMT")) {
    command_set_modified_time(session, argument);
    return;
  }
  if (!strcmp(command, "OPTS")) {
    command_set_options(session, argument);
    return;
  }
  if (!strcmp(command, "REST")) {
    command_set_restart(session, argument);
    return;
  }
  if (!strcmp(command, "PWD") || !strcmp(command, "XPWD")) {
    queue_reply(session, "257 \"%s\"\r\n", session->cwd);
    return;
  }
  if (!strcmp(command, "TYPE")) {
    if (!strcasecmp(argument, "I") || !strcasecmp(argument, "L 8")) {
      session->binary = true;
      queue_reply(session, "200 Binary\r\n");
    } else if (!strcasecmp(argument, "A") || !strcasecmp(argument, "A N")) {
      session->binary = false;
      queue_reply(session, "200 ASCII; local LF line endings\r\n");
    } else {
      queue_reply(session, "504 Unsupported type\r\n");
    }
    return;
  }
  if (!strcmp(command, "MODE") || !strcmp(command, "STRU")) {
    queue_reply(session,
                (!strcasecmp(argument, !strcmp(command, "MODE") ? "S" : "F"))
                    ? "200 OK\r\n"
                    : "504 Unsupported\r\n");
    return;
  }
  if (!strcmp(command, "PASV") || !strcmp(command, "EPSV")) {
    command_open_passive(session, command, argument);
    return;
  }
  if (dispatch_management_command(session, command, argument, rename_ready)) {
    return;
  }
  dispatch_path_command(session, command, argument, restart);
}

// RFC 854 IAC framing precedes FTP line/UTF-8 validation (RFC 959 section 5.2).
// No Telnet options are enabled: DO/WILL receive WONT/DONT. IP/DM and other
// two-byte commands are consumed; ABOR itself performs cancellation. lwIP's
// urgent-marked payload follows the normal receive path, tested with real TCP.
// Subnegotiation is ignored with a byte bound, never stored on heap/stack.
enum {
  TELNET_DATA,
  TELNET_IAC,
  TELNET_WILL,
  TELNET_WONT,
  TELNET_DO,
  TELNET_DONT,
  TELNET_SB,
  TELNET_SB_IAC
};

static int telnet_byte(FtpSession *session, uint8_t c) {
  switch (session->telnet_state) {
    case TELNET_DATA:
      if (c != 255) {
        return 1;
      }
      session->telnet_state = TELNET_IAC;
      return 0;
    case TELNET_IAC:
      session->telnet_state = TELNET_DATA;
      if (c == 255) {
        return 1; /* Escaped literal; still subject to UTF-8 validation. */
      }
      if (c == 251) {
        session->telnet_state = TELNET_WILL;
      } else if (c == 252) {
        session->telnet_state = TELNET_WONT;
      } else if (c == 253) {
        session->telnet_state = TELNET_DO;
      } else if (c == 254) {
        session->telnet_state = TELNET_DONT;
      } else if (c == 250) {
        session->telnet_state = TELNET_SB;
        session->telnet_bytes = 0;
      }
      return 0;
    case TELNET_WILL:
    case TELNET_DO:
      // ftp_feed never consumes input while a control reply is pending.
      session->reply[0] = (char)255;
      session->reply[1] =
          (char)(session->telnet_state == TELNET_DO ? 252 : 254);
      session->reply[2] = (char)c;
      session->reply_length = 3;
      // fall through
    case TELNET_WONT:
    case TELNET_DONT:
      session->telnet_state = TELNET_DATA;
      return 0;
    case TELNET_SB:
    case TELNET_SB_IAC:
      if (++session->telnet_bytes > FTP_LINE) {
        return -1;
      }
      if (session->telnet_state == TELNET_SB_IAC) {
        session->telnet_state = c == 240 ? TELNET_DATA : TELNET_SB;
      } else if (c == 255) {
        session->telnet_state = TELNET_SB_IAC;
      }
      return 0;
    default:
      return -1;
  }
}

size_t ftp_feed(FtpSession *session, const uint8_t *data, size_t length) {
  size_t used = 0;
  while (used < length && !session->dead && !session->closing &&
         !session->quit_pending && !session->reply_length) {
    uint8_t byte = data[used++];
    session->last = session->now;
    int decoded = telnet_byte(session, byte);
    if (decoded < 0) {
      goto malformed;
    }
    if (!decoded) {
      continue;
    }
    if (session->cr && byte != '\n') {
      goto malformed;
    }
    if (byte == '\n') {
      session->cr = false;
      session->line[session->command_length] = 0;
      if (!ftp_utf8(session->line)) {
        goto malformed;
      }
      dispatch_command(session);
      erase(session->line, sizeof(session->line));
      session->command_length = 0;
      break;
    }
    if (byte == '\r') {
      session->cr = true;
      continue;
    }
    if (byte < 32 || byte == 127 ||
        session->command_length >= sizeof(session->line) - 1) {
      goto malformed;
    }
    session->line[session->command_length++] = (char)byte;
    continue;
  malformed:
    ++session->result.malformed;
    enqueue_event(session, FTP_EVENT_MALFORMED, 500);
    erase(session->line, sizeof(session->line));
    session->command_length = 0;
    begin_transfer_cleanup(session, 0);
    queue_reply(session, "500 Malformed or overlong line\r\n");
    session->closing = true;
  }
  return used;
}

void ftp_connected(FtpSession *session) {
  session->connected = true;
  session->progress = session->now;
}

void ftp_data_lost(FtpSession *session) {
  session->connected = false;
  // EOF is delivered only after the adapter has handed off every received
  // byte. The remaining writes/sync/close/publication no longer need TCP.
  // Preserve any cleanup already requested by ABOR, control loss or disk error.
  if (session->uploading && session->upload_eof &&
      session->result.transferring) {
    return;
  }
  if (session->result.transferring) {
    ++session->result.aborts;
    begin_transfer_cleanup(session, 426);
  } else {
    close_transfer_sockets(session);
  }
}

size_t ftp_upload_receive(FtpSession *session,
                          const uint8_t *data,
                          size_t length) {
  if (session->state != FTP_UPLOAD_RECEIVING || session->upload_eof ||
      session->chunk_length || session->storage_pending || !length) {
    return 0;
  }
  // Local text uses LF; RFC 959/854 NVT uses CRLF and CR-NUL. Retain one CR
  // across receive boundaries. Bare LF and malformed bare CR are preserved,
  // including a final CR at EOF. Other bytes (including UTF-8) pass unchanged.
  // Reserve space for a CR retained from the previous call, so disk jobs are
  // still <=1024 bytes. Credit counts WIRE bytes, not converted disk bytes.
  bool had_pending_cr = session->ascii_cr;
  size_t limit = FTP_CHUNK - (had_pending_cr ? 1u : 0u), disk_bytes = 0;
  if (length > limit) {
    length = limit;
  }
  if (session->binary) {
    memcpy(session->chunk, data, length);
    disk_bytes = length;
  } else {
    for (size_t i = 0; i < length; ++i) {
      uint8_t byte = data[i];
      if (session->ascii_cr) {
        session->ascii_cr = false;
        if (byte == '\n') {
          session->chunk[disk_bytes++] = '\n';
          continue;
        }
        session->chunk[disk_bytes++] = '\r';
        if (byte == 0) {
          continue;
        }
      }
      if (byte == '\r') {
        session->ascii_cr = true;
      } else {
        session->chunk[disk_bytes++] = byte;
      }
    }
  }
  if ((uint64_t)session->offset + session->upload_written + disk_bytes +
          (session->ascii_cr ? 1u : 0u) >
      FTP_UPLOAD_MAX_FILE) {
    begin_transfer_cleanup(session, 552);
    return 0;
  }
  session->chunk_length = disk_bytes;
  session->chunk_receive_credit =
      length + (had_pending_cr ? 1u : 0u) - (session->ascii_cr ? 1u : 0u);
  session->upload_received += length;
  session->result.received += length;
  session->progress = session->last = session->now;
  return length;
}

size_t ftp_upload_credit(FtpSession *session) {
  size_t bytes = session->credit;
  session->credit = 0;
  return bytes;
}

void ftp_upload_eof(FtpSession *session) {
  if (session->state == FTP_UPLOAD_RECEIVING ||
      session->state == FTP_UPLOAD_CHECKPOINT) {
    session->upload_eof = true;
    session->progress = session->last = session->now;
  }
}

void ftp_acked(FtpSession *session, size_t bytes) {
  if (bytes > session->transfer_queued - session->transfer_acked) {
    begin_transfer_cleanup(session, 426);
    return;
  }
  session->transfer_acked += bytes;
  session->result.acked += bytes;
  session->progress = session->last = session->now;
}

void ftp_control_lost(FtpSession *session) {
  session->dead = true;
  session->reply_length = 0;
  erase(session->line, sizeof(session->line));
  begin_transfer_cleanup(session, 0);
}

void ftp_stop(FtpSession *session) {
  session->result.running = false;
  ftp_control_lost(session);
}

bool ftp_session_done(const FtpSession *session) {
  return (session->dead || session->closing) && !session->reply_length &&
         session->state == FTP_IDLE && !session->storage_pending;
}

// Permissions describe new commands, not an accepted operation's retained
// write grant. FAT read-only objects may be renamed but not deleted; directory
// RDO does not prevent creating children. Locks, nonempty directories and I/O
// failures remain command-time checks: these facts are advisory, not promises.
static const char *permission_fact(const FtpSession *session,
                                   const FtpFsResult *storage_result,
                                   bool root) {
  bool writable = session->config->writes && session->config->unlocked;
  if (storage_result->directory) {
    if (!writable) {
      return "el";
    }
    if (root) {
      return "celmp";
    }
    return storage_result->read_only ? "ceflmp" : "cdeflmp";
  }
  if (!writable) {
    return "r";
  }
  // "a": APPE may extend the file. FAT read-only files refuse every write.
  return storage_result->read_only ? "fr" : "adfrw";
}

static int facts_line(FtpSession *session,
                      const FtpFsResult *storage_result,
                      const char *name,
                      char *out,
                      size_t capacity) {
  char type[16] = "", size[32] = "", modify[24] = "", perm[16] = "", stamp[15];
  if (session->facts & kFactType) {
    snprintf(type,
             sizeof(type),
             "type=%s;",
             storage_result->directory ? "dir" : "file");
  }
  if ((session->facts & kFactSize) && !storage_result->directory) {
    snprintf(
        size, sizeof(size), "size=%lu;", (unsigned long)storage_result->size);
  }
  if ((session->facts & kFactModify) && storage_result->has_time &&
      ftp_time_text(storage_result->modified, stamp)) {
    snprintf(modify, sizeof(modify), "modify=%s;", stamp);
  }
  if (session->facts & kFactPerm) {
    // MLST supplies a canonical absolute path; MLSD supplies validated leaves
    // (never ".", ".." or "/"), so only MLST can describe the export root.
    snprintf(perm,
             sizeof(perm),
             "perm=%s;",
             permission_fact(session, storage_result, !strcmp(name, "/")));
  }
  return snprintf(
      out, capacity, "%s%s%s%s %s\r\n", type, size, modify, perm, name);
}

// LIST permissions describe configured application access, not POSIX ownership.
// Directory x means traversal; FAT RDO applies to regular files, not
// directories. A writer lock or a later storage error can still refuse a listed
// operation.
static bool listing_line(FtpSession *session,
                         const FtpFsResult *storage_result,
                         const char *name) {
  int n;
  if (session->listing_names) {
    n = snprintf((char *)session->chunk, FTP_CHUNK, "%s\r\n", name);
  } else if (session->machine_listing) {
    n = facts_line(
        session, storage_result, name, (char *)session->chunk, FTP_CHUNK);
  } else {
    char date[24] = "??? ?? ????", stamp[15], check[15];
    int64_t local;
    // Validate UTC first, bounding arithmetic even for malformed adapter input.
    if (storage_result->has_time &&
        ftp_time_text(storage_result->modified, check) &&
        ftp_zone_local(storage_result->modified,
                       session->config->timezone_offset_minutes,
                       session->config->zone,
                       &local) &&
        ftp_time_text(local, stamp)) {
      static const char *months[] = {"Jan",
                                     "Feb",
                                     "Mar",
                                     "Apr",
                                     "May",
                                     "Jun",
                                     "Jul",
                                     "Aug",
                                     "Sep",
                                     "Oct",
                                     "Nov",
                                     "Dec"};
      unsigned month =
          (unsigned)(stamp[4] - '0') * 10 + (unsigned)(stamp[5] - '0');
      unsigned day =
          (unsigned)(stamp[6] - '0') * 10 + (unsigned)(stamp[7] - '0');
      // Six-month convention: 183 days, with one hour of clock-skew tolerance.
      // If RTC is unavailable, retain the explicit year rather than inventing
      // now.
      bool recent =
          storage_result->has_clock &&
          ftp_time_text(storage_result->observed_at, check) &&
          storage_result->modified >=
              storage_result->observed_at - 183LL * 86400 &&
          storage_result->modified <= storage_result->observed_at + 3600;
      if (recent) {
        snprintf(date,
                 sizeof(date),
                 "%s %2u %.2s:%.2s",
                 months[month - 1],
                 day,
                 stamp + 8,
                 stamp + 10);
      } else {
        snprintf(
            date, sizeof(date), "%s %2u  %.4s", months[month - 1], day, stamp);
      }
    }
    bool writable = session->config->writes && session->config->unlocked &&
                    (storage_result->directory || !storage_result->read_only);
    const char *mode = storage_result->directory
                           ? (writable ? "drwxrwxrwx" : "dr-xr-xr-x")
                           : (writable ? "-rw-rw-rw-" : "-r--r--r--");
    n = snprintf((char *)session->chunk,
                 FTP_CHUNK,
                 "%s 1 ftp ftp %13lu %s %s\r\n",
                 mode,
                 (unsigned long)storage_result->size,
                 date,
                 name);
  }
  if (n < 0 || (size_t)n >= FTP_CHUNK) {
    return false;
  }
  session->chunk_length = (size_t)n;
  return true;
}

// Completed jobs retain their resource and byte-accounting effects after
// cancellation. In particular, a successful OPEN must still be closed and a
// completed write must be counted before the cleanup path runs. Short/oversized
// writes become errors here, before receive credit or success can be published.
static void account_storage_completion(FtpSession *session,
                                       FtpFsResult *storage_result,
                                       FtpOp operation,
                                       uint32_t elapsed_ms) {
  if (operation == FTP_SOURCE_OPEN && !storage_result->error) {
    session->source = true;
  }
  if (operation == FTP_SOURCE_CLOSE) {
    session->source = false;
  }
  if ((operation == FTP_OPEN || operation == FTP_DIRECT_OPEN) &&
      !storage_result->error) {
    session->file = true;
  }
  if (operation == FTP_UPLOAD_CREATE && !storage_result->error) {
    session->file = true;
    session->temp_owned = true;
  }
  if (operation == FTP_UPLOAD_WRITE) {
    ++session->result.write_jobs;
    session->result.write_ms += elapsed_ms;
    if (storage_result->bytes > session->pending_write_length) {
      storage_result->error = 1;
      storage_result->bytes = 0;
    }
    if (session->prefix_write) {
      session->result.prefix_copied += storage_result->bytes;
    } else {
      session->upload_written += storage_result->bytes;
      session->result.written += storage_result->bytes;
    }
    if (!storage_result->error &&
        storage_result->bytes != session->pending_write_length) {
      storage_result->error = 1;
    }
    if (!storage_result->error) {
      if (!session->prefix_write) {
        session->credit += session->chunk_receive_credit;
      }
      session->chunk_receive_credit = 0;
      session->chunk_length = 0;
      session->progress = session->last = session->now;
    }
  }
  if ((operation == FTP_UPLOAD_SYNC ||
       (operation == FTP_CLOSE && session->uploading &&
        session->direct_upload)) &&
      !storage_result->error) {
    session->result.synced += session->upload_written - session->upload_synced;
    session->upload_synced = session->upload_written;
    session->sync_at = session->now;
  }
  if (operation == FTP_UPLOAD_DROP) {
    session->temp_owned = false;
    if (storage_result->error) {
      ++session->result.retained_temps;
    }
  }
  if (operation == FTP_UPLOAD_PUBLISH) {
    // Rename may have changed metadata before an I/O/sync error. Never unlink
    // either name after an ambiguous commit, which could destroy shared data.
    session->temp_owned = false;
    if (storage_result->error) {
      ++session->result.retained_temps;
    } else {
      ++session->result.uploads;
    }
  }
}

// Expected missing/collision retries have already been handled by the caller.
// Preserve the first failure and never turn a cancelled cleanup into success.
static void complete_storage_error(FtpSession *session,
                                   const FtpFsResult *storage_result,
                                   FtpOp operation) {
  if (!session->failure_result) {
    session->failure_op = operation;
    session->failure_result = storage_result->error;
  }
  ++session->result.fs_errors;
  if (storage_result->error != FTP_UPLOAD_MISSING &&
      storage_result->error != FTP_UPLOAD_EXISTS &&
      storage_result->error != FTP_FS_DENIED &&
      storage_result->error != FTP_FS_BUSY &&
      storage_result->error != FTP_UPLOAD_RANGE) {
    ++session->result.io_errors;
    FtpEvent *failure =
        enqueue_event(session, FTP_EVENT_STORAGE_ERROR, storage_result->error);
    if (failure) {
      failure->failure_op = operation;
      failure->failure_result = storage_result->error;
    }
  }
  if (session->state == FTP_CLEANUP) {
    if (session->completion != 0) {
      session->completion = 451;
    }
    return;
  }
  begin_transfer_cleanup(session,
                         storage_result->error == FTP_UPLOAD_RANGE ? 554
                         : storage_result->error == FTP_FS_BUSY    ? 450
                         : storage_result->error == FTP_FS_DENIED ||
                                 storage_result->error == FTP_UPLOAD_MISSING ||
                                 storage_result->error == FTP_UPLOAD_EXISTS
                             ? 550
                             : 451);
  return;
}

// Advance staged/direct upload work only after common accounting and error
// handling. Return true only for a state owned by this handler; false leaves it
// untouched.
static bool complete_upload_job(FtpSession *session,
                                const FtpFsResult *storage_result) {
  switch (session->state) {
    case FTP_UPLOAD_CHECK:
      if (storage_result->directory) {
        begin_transfer_cleanup(session, 550);
        break;
      }
      if (session->append) {
        session->offset = storage_result->size;
      }
      if (session->offset > storage_result->size) {
        begin_transfer_cleanup(session, 554);
      } else if (session->direct_upload) {
        // Only APPE checks first in direct mode. The exclusive open below
        // revalidates this offset while it holds the file's lock.
        session->state = FTP_DIRECT_CREATING;
      } else {
        session->state =
            session->offset ? FTP_PREFIX_OPEN : FTP_UPLOAD_CREATING;
      }
      break; /* Existing files are replaced only after successful staging. */
    case FTP_PREFIX_OPEN:
      session->state = FTP_UPLOAD_CREATING;
      break;
    case FTP_UPLOAD_CREATING:
      if (session->source) {
        session->prefix_remaining = session->offset;
        session->state = FTP_PREFIX_READ;
      } else {
        enqueue_event(session, FTP_EVENT_UPLOAD_START, 0);
        queue_reply(session,
                    "150 Opening %s upload connection\r\n",
                    session->binary ? "binary" : "ASCII");
        session->state = FTP_UPLOAD_RECEIVING;
      }
      break;
    case FTP_PREFIX_READ:
      if (!storage_result->bytes || storage_result->bytes > FTP_CHUNK) {
        begin_transfer_cleanup(session, 451);
        break;
      }
      session->chunk_length = storage_result->bytes > session->prefix_remaining
                                  ? session->prefix_remaining
                                  : storage_result->bytes;
      memcpy(session->chunk, storage_result->data, session->chunk_length);
      session->prefix_remaining -= (uint32_t)session->chunk_length;
      session->result.file_read += storage_result->bytes;
      session->state = FTP_PREFIX_WRITE;
      break;
    case FTP_PREFIX_WRITE:
      session->state =
          session->prefix_remaining ? FTP_PREFIX_READ : FTP_PREFIX_CLOSE;
      break;
    case FTP_PREFIX_CLOSE:
      // REST requires TYPE I, but APPE may add text to the copied prefix.
      enqueue_event(session, FTP_EVENT_UPLOAD_START, 0);
      queue_reply(session,
                  "150 Opening %s upload connection\r\n",
                  session->binary ? "binary" : "ASCII");
      session->state = FTP_UPLOAD_RECEIVING;
      break;
    case FTP_DIRECT_CREATING:
      enqueue_event(session, FTP_EVENT_UPLOAD_START, 0);
      queue_reply(session,
                  "150 Opening %s upload connection\r\n",
                  session->binary ? "binary" : "ASCII");
      session->state = FTP_UPLOAD_RECEIVING;
      break;
    case FTP_UPLOAD_TRUNCATING:
      session->state = FTP_UPLOAD_SYNCING;
      break;
    case FTP_UPLOAD_CHECKPOINT:
      session->state = FTP_UPLOAD_RECEIVING;
      break;
    case FTP_UPLOAD_RECEIVING:
      break;
    case FTP_UPLOAD_SYNCING:
      session->state = FTP_UPLOAD_CLOSING;
      break;
    case FTP_UPLOAD_CLOSING:
      if (session->direct_upload) {
        ++session->result.uploads;
        session->state = FTP_UPLOAD_FINISHED;
      } else {
        session->state = FTP_UPLOAD_PUBLISHING;
      }
      break;
    case FTP_UPLOAD_PUBLISHING:
      session->state = FTP_UPLOAD_FINISHED;
      break;
    default:
      return false;
  }
  return true;
}

// Complete a metadata or management operation without opening a data
// connection. Return true only for a state owned by this handler; false leaves
// it untouched.
static bool complete_metadata_job(FtpSession *session,
                                  const FtpFsResult *storage_result) {
  switch (session->state) {
    case FTP_RENAME_FROM:
      if (!session->rename_pending) {
        queue_reply(session, "503 Rename selection cancelled\r\n");
        session->state = FTP_IDLE;
        break;
      }
      session->rename_pending = false;
      strcpy(session->rename_from, session->path);
      session->rename_ready = true;
      session->state = FTP_IDLE;
      queue_reply(session, "350 Source accepted; send RNTO\r\n");
      break;
    case FTP_MFMT: {
      int64_t utc;
      char stamp[15];
      if (!ftp_zone_fat_utc(session->fat_time,
                            session->config->timezone_offset_minutes,
                            session->config->zone,
                            &utc) ||
          !ftp_time_text(utc, stamp)) {
        begin_transfer_cleanup(session, 451);
        break;
      }
      queue_reply(session, "213 Modify=%s; %s\r\n", stamp, session->path);
      enqueue_event(session, FTP_EVENT_MANAGED, FTP_SET_TIME);
      session->state = FTP_IDLE;
      break;
    }
    case FTP_MANAGE:
      enqueue_event(session, FTP_EVENT_MANAGED, (int)session->management);
      if (session->management == FTP_MKDIR) {
        queue_reply(session, "257 \"%s\" created\r\n", session->path);
      } else {
        queue_reply(session, "250 File operation complete\r\n");
      }
      session->state = FTP_IDLE;
      break;
    case FTP_CWD_STAT:
      if (storage_result->directory) {
        strcpy(session->cwd, session->path);
        queue_reply(session, "250 Directory changed\r\n");
      } else {
        queue_reply(session, "550 Not a directory\r\n");
      }
      session->state = FTP_IDLE;
      break;
    case FTP_SIZE_STAT:
      if (storage_result->directory) {
        queue_reply(session, "550 Not a file\r\n");
      } else {
        queue_reply(
            session, "213 %lu\r\n", (unsigned long)storage_result->size);
      }
      session->state = FTP_IDLE;
      break;
    case FTP_MDTM_STAT: {
      char stamp[15];
      if (storage_result->directory || !storage_result->has_time ||
          !ftp_time_text(storage_result->modified, stamp)) {
        queue_reply(session, "550 Modification time unavailable\r\n");
      } else {
        queue_reply(session, "213 %s\r\n", stamp);
      }
      session->state = FTP_IDLE;
      break;
    }
    case FTP_MLST_STAT: {
      // Format into the session's larger control buffer, not its 1 KiB data
      // chunk.
      queue_reply(session, "250-Listing\r\n ");
      int n = facts_line(session,
                         storage_result,
                         session->path,
                         session->reply + session->reply_length,
                         sizeof(session->reply) - session->reply_length);
      if (n < 0 ||
          (size_t)n >= sizeof(session->reply) - session->reply_length) {
        session->reply_length = 0;
        queue_reply(session, "451 Metadata too large\r\n");
      } else {
        session->reply_length += (size_t)n;
        queue_reply(session, "250 End\r\n");
      }
      session->state = FTP_IDLE;
      break;
    }
    default:
      return false;
  }
  return true;
}

// Prepare the next download/listing chunk; TCP queuing and ACKs remain in
// ftp_tick. Return true only for a state owned by this handler; false leaves it
// untouched.
static bool complete_read_job(FtpSession *session,
                              const FtpFsResult *storage_result) {
  switch (session->state) {
    case FTP_RETR_STAT:
      if (storage_result->directory) {
        begin_transfer_cleanup(session, 550);
      } else if (session->offset > storage_result->size) {
        begin_transfer_cleanup(session, 554);
      } else {
        session->remaining = storage_result->size - session->offset;
        // Text conversion can expand the file on the wire.
        session->download_total = session->binary ? session->remaining : 0;
        session->state = FTP_RETR_OPEN;
      }
      break;
    case FTP_RETR_OPEN:
      if (session->offset) {
        session->state = FTP_RETR_SEEK;
        break;
      }
      // fall through
    case FTP_RETR_SEEK:
      enqueue_event(session, FTP_EVENT_DOWNLOAD_START, 0);
      queue_reply(session,
                  "150 Opening %s data connection\r\n",
                  session->binary ? "binary" : "ASCII");
      session->state = FTP_FILE_READ;
      break;
    case FTP_LIST_STAT:
      if (storage_result->directory) {
        session->state = FTP_LIST_OPEN;
        break;
      }
      if (session->machine_listing) {
        begin_transfer_cleanup(session, 550);
        break;
      } /* MLSD is directory-only. */
      if (!listing_line(
              session, storage_result, strrchr(session->path, '/') + 1)) {
        begin_transfer_cleanup(session, 451);
        break;
      }
      session->listing_single = true;
      queue_reply(session, "150 Opening listing data connection\r\n");
      session->state = FTP_LIST_READ;
      break;
    case FTP_LIST_OPEN:
      queue_reply(session, "150 Opening listing data connection\r\n");
      session->state = FTP_LIST_READ;
      break;
    case FTP_FILE_READ:
      if (storage_result->bytes > FTP_CHUNK ||
          storage_result->bytes > session->remaining ||
          (!storage_result->bytes && session->remaining)) {
        begin_transfer_cleanup(session, 451);
        break;
      }
      session->chunk_length = 0;
      if (session->binary) {
        memcpy(session->chunk, storage_result->data, storage_result->bytes);
        session->chunk_length = storage_result->bytes;
      } else {
        for (size_t i = 0; i < storage_result->bytes; ++i) {
          uint8_t c = storage_result->data[i];
          if (c == '\n' || c == '\r') {
            session->chunk[session->chunk_length++] = '\r';
            session->chunk[session->chunk_length++] = c == '\n' ? '\n' : 0;
          } else {
            session->chunk[session->chunk_length++] = c;
          }
        }
      }
      session->remaining -= storage_result->bytes;
      session->result.file_read += storage_result->bytes;
      break;
    case FTP_LIST_READ:
      if (storage_result->end) {
        session->state = FTP_FINISH;
        break;
      }
      if (!memchr(storage_result->name, 0, sizeof(storage_result->name)) ||
          !ftp_name(storage_result->name)) {
        ++session->result.skipped_entries;
        break;
      }
      if (!listing_line(session, storage_result, storage_result->name)) {
        begin_transfer_cleanup(session, 451);
      }
      break;
    default:
      return false;
  }
  return true;
}

// Feed each read into the session's digest. The reply waits for the handle to
// close, so a failed close never reports a digest. Return true only for a
// state owned by this handler; false leaves it untouched.
static bool complete_hash_job(FtpSession *session,
                              const FtpFsResult *storage_result) {
  switch (session->state) {
    case FTP_HASH_STAT:
      if (storage_result->directory) {
        queue_reply(session, "550 Not a file\r\n");
        session->state = FTP_IDLE;
      } else if (!sha256_start(&session->hash)) {
        begin_transfer_cleanup(session, 451);
      } else {
        session->hash_bytes = 0;
        session->hash_yield = false;
        session->state = FTP_HASH_OPEN;
      }
      break;
    case FTP_HASH_OPEN:
      session->state = FTP_HASH_READ;
      break;
    case FTP_HASH_READ:
      if (storage_result->bytes > FTP_CHUNK ||
          session->hash_bytes + storage_result->bytes > FTP_UPLOAD_MAX_FILE ||
          !sha256_update(
              &session->hash, storage_result->data, storage_result->bytes)) {
        begin_transfer_cleanup(session, 451);
        break;
      }
      session->hash_bytes += storage_result->bytes;
      session->result.file_read += storage_result->bytes;
      // Progress is activity: a long digest must not reach the idle timeout.
      session->last = session->now;
      if (storage_result->bytes < FTP_CHUNK) {
        // A short read is end of file; the open handle excludes writers.
        session->state = FTP_HASH_CLOSE;
      } else {
        session->hash_yield = true;
      }
      break;
    case FTP_HASH_CLOSE: {
      uint8_t digest[32];
      char text[65];
      if (!sha256_finish(digest, &session->hash)) {
        begin_transfer_cleanup(session, 451);
        break;
      }
      for (unsigned i = 0; i < sizeof(digest); ++i) {
        snprintf(text + 2 * i, 3, "%02x", digest[i]);
      }
      if (session->hash_draft_reply) {
        // draft-bryan-ftpext-hash: inclusive byte range, then the digest.
        // An empty file has no last byte; the range stays 0-0.
        queue_reply(
            session,
            "213 SHA-256 0-%llu %s %s\r\n",
            (unsigned long long)(session->hash_bytes ? session->hash_bytes - 1
                                                     : 0),
            text,
            session->path);
      } else {
        queue_reply(session, "250 %s\r\n", text);
      }
      session->last = session->now;
      session->state = FTP_IDLE;
      break;
    }
    default:
      return false;
  }
  return true;
}

// Retire the accepted job once, then account ownership/bytes before looking at
// the current state: cancellation may have changed it while storage was busy.
static void complete_storage_job(FtpSession *session,
                                 FtpFsResult *storage_result) {
  FtpOp operation = session->job;
  session->storage_pending = false;
  session->job = FTP_FS_NONE;
  uint32_t elapsed_ms = session->now - session->job_at;
  if (elapsed_ms > session->result.max_fs_ms) {
    session->result.max_fs_ms = elapsed_ms;
  }
  account_storage_completion(session, storage_result, operation, elapsed_ms);
  if (session->state == FTP_UPLOAD_CHECK && !session->offset &&
      storage_result->error == FTP_UPLOAD_MISSING) {
    session->state =
        session->direct_upload ? FTP_DIRECT_CREATING : FTP_UPLOAD_CREATING;
    return;
  }
  if (session->state == FTP_UPLOAD_CREATING &&
      storage_result->error == FTP_UPLOAD_EXISTS &&
      session->temp_attempts < kTemporaryNameAttempts) {
    session->temporary[0] = 0;
    return;
  }
  if (operation == FTP_DIROPEN && !storage_result->error) {
    session->dir = true;
  }
  if (operation == FTP_CLOSE) {
    session->file = false;
  }
  if (operation == FTP_DIRCLOSE) {
    session->dir = false;
  }
  if (storage_result->error) {
    complete_storage_error(session, storage_result, operation);
    return;
  }

  if (session->state == FTP_CLEANUP) {
    return;
  }
  if (complete_upload_job(session, storage_result) ||
      complete_metadata_job(session, storage_result) ||
      complete_hash_job(session, storage_result)) {
    return;
  }
  complete_read_job(session, storage_result);
}

// Drain exactly one accepted resource at a time before reporting cancellation.
// False leaves cleanup pending (including control-reply backpressure).
static bool advance_cleanup(FtpSession *session) {
  if (session->source) {
    start_storage_job(session, FTP_SOURCE_CLOSE);
    return false;
  }
  if (session->file) {
    start_storage_job(session, FTP_CLOSE);
    return false;
  }
  if (session->dir) {
    start_storage_job(session, FTP_DIRCLOSE);
    return false;
  }
  if (session->temp_owned) {
    start_storage_job(session, FTP_UPLOAD_DROP);
    return false;
  }
  if (session->reply_length) {
    return false;
  }
  if (session->completion == 226) {
    queue_reply(session, "426 Transfer aborted\r\n226 Abort complete\r\n");
  } else if (session->completion && session->failure_result) {
    queue_reply(
        session,
        "%d Filesystem failure: %s (operation %u, result %d)\r\n",
        session->completion,
        ftp_failure_reason(
            session->completion, session->failure_op, session->failure_result),
        (unsigned)session->failure_op,
        session->failure_result);
  } else if (session->completion) {
    queue_reply(session,
                "%d %s\r\n",
                session->completion,
                ftp_failure_reason(session->completion, FTP_FS_NONE, 0));
  }
  if (session->result.transferring) {
    FtpEvent *failure =
        enqueue_event(session, FTP_EVENT_TRANSFER_FAILED, session->completion);
    if (failure) {
      failure->failure_op = session->failure_op;
      failure->failure_result = session->failure_result;
    }
  }
  session->failure_op = FTP_FS_NONE;
  session->failure_result = 0;
  session->transfer_kind = FTP_TRANSFER_NONE;
  session->state = FTP_IDLE;
  session->result.transferring = false;
  session->completion = 0;
  session->uploading = false;
  session->upload_eof = false;
  session->credit = 0;
  session->chunk_receive_credit = 0;
  session->ascii_cr = false;
  // A cancelled or failed digest leaves no partial state for the next command.
  sha256_clear(&session->hash);
  session->hash_bytes = 0;
  session->hash_yield = false;
  return true;
}

static bool advance_upload(FtpSession *session, uint32_t now) {
  switch (session->state) {
    case FTP_DIRECT_CREATING:
      start_storage_job(session, FTP_DIRECT_OPEN);
      break;
    case FTP_UPLOAD_TRUNCATING:
      start_storage_job(session, FTP_UPLOAD_TRUNCATE);
      break;
    case FTP_UPLOAD_CHECKPOINT:
      start_storage_job(session, FTP_UPLOAD_SYNC);
      break;
    case FTP_UPLOAD_CHECK:
      start_storage_job(session, FTP_STAT);
      break;
    case FTP_PREFIX_OPEN:
      start_storage_job(session, FTP_SOURCE_OPEN);
      break;
    case FTP_PREFIX_READ:
      start_storage_job(session, FTP_SOURCE_READ);
      break;
    case FTP_PREFIX_WRITE:
      start_storage_job(session, FTP_UPLOAD_WRITE);
      break;
    case FTP_PREFIX_CLOSE:
      start_storage_job(session, FTP_SOURCE_CLOSE);
      break;
    case FTP_UPLOAD_CREATING:
      if (!session->temporary[0]) {
        size_t dir = (size_t)(strrchr(session->path, '/') - session->path) + 1;
        if (dir + 12 >= sizeof(session->temporary) ||
            temp_sequence >= 0x0fffffff) {
          begin_transfer_cleanup(session, 452);
          break;
        }
        memcpy(session->temporary, session->path, dir);
        snprintf(session->temporary + dir,
                 sizeof(session->temporary) - dir,
                 "F%07lX.TMP",
                 (unsigned long)++temp_sequence);
        ++session->temp_attempts;
      }
      start_storage_job(session, FTP_UPLOAD_CREATE);
      break;
    case FTP_UPLOAD_RECEIVING:
      if (session->direct_upload &&
          session->upload_written > session->upload_synced &&
          now - session->sync_at >= kDirectUploadSyncMs) {
        session->state = FTP_UPLOAD_CHECKPOINT;
        start_storage_job(session, FTP_UPLOAD_SYNC);
      } else if (session->chunk_length) {
        start_storage_job(session, FTP_UPLOAD_WRITE);
      } else if (session->upload_eof && session->ascii_cr) {
        session->chunk[0] = '\r';
        session->chunk_length = session->chunk_receive_credit = 1;
        session->ascii_cr = false;
        start_storage_job(session, FTP_UPLOAD_WRITE);
      } else if (session->upload_eof) {
        session->state =
            session->direct_upload ? FTP_UPLOAD_TRUNCATING : FTP_UPLOAD_SYNCING;
        start_storage_job(
            session,
            session->direct_upload ? FTP_UPLOAD_TRUNCATE : FTP_UPLOAD_SYNC);
      }
      break;
    case FTP_UPLOAD_SYNCING:
      start_storage_job(session, FTP_UPLOAD_SYNC);
      break;
    case FTP_UPLOAD_CLOSING:
      start_storage_job(session, FTP_CLOSE);
      break;
    case FTP_UPLOAD_PUBLISHING:
      start_storage_job(session, FTP_UPLOAD_PUBLISH);
      break;
    case FTP_UPLOAD_FINISHED:
      if (!session->io.close_data(session->io.ctx, false)) {
        break;
      }
      session->connected = false;
      session->io.unlisten(session->io.ctx);
      session->passive_port = 0;
      enqueue_event(session, FTP_EVENT_TRANSFER_DONE, 226);
      session->transfer_kind = FTP_TRANSFER_NONE;
      session->state = FTP_IDLE;
      session->result.transferring = false;
      session->uploading = false;
      ++session->result.transfers;
      queue_reply(session, "226 Transfer complete\r\n");
      break;
    default:
      return false;
  }
  return true;
}

static bool advance_metadata(FtpSession *session) {
  switch (session->state) {
    case FTP_MFMT:
      start_storage_job(session, FTP_SET_TIME);
      break;
    case FTP_MANAGE:
      start_storage_job(session, session->management);
      break;
    case FTP_MDTM_STAT:
    case FTP_MLST_STAT:
    case FTP_RENAME_FROM:
    case FTP_CWD_STAT:
    case FTP_SIZE_STAT:
    case FTP_RETR_STAT:
    case FTP_LIST_STAT:
    case FTP_HASH_STAT:
      start_storage_job(session, FTP_STAT);
      break;
    default:
      return false;
  }
  return true;
}

static bool advance_download(FtpSession *session) {
  switch (session->state) {
    case FTP_RETR_SEEK:
      start_storage_job(session, FTP_SEEK);
      break;
    case FTP_RETR_OPEN:
      start_storage_job(session, FTP_OPEN);
      break;
    case FTP_LIST_OPEN:
      start_storage_job(session, FTP_DIROPEN);
      break;
    case FTP_FILE_READ:
    case FTP_LIST_READ:
      if (!session->connected) {
        break;
      }
      if (session->chunk_length) {
        size_t n = session->chunk_length > FTP_CHUNK ? FTP_CHUNK
                                                     : session->chunk_length;
        if (!session->io.data(session->io.ctx, session->chunk, n)) {
          break;
        }
        session->transfer_queued += n;
        session->result.queued += n;
        session->chunk_length -= n;
        if (session->chunk_length) {
          memmove(session->chunk, session->chunk + n, session->chunk_length);
          break;
        }
        // data() copied the complete chunk; start the next bounded asynchronous
        // read now rather than spending another radio-poll interval idle.
      }
      if (session->state == FTP_LIST_READ && session->listing_single) {
        session->state = FTP_FINISH;
        break;
      }
      if (session->state == FTP_FILE_READ && !session->remaining) {
        session->state = FTP_FINISH;
        break;
      }
      start_storage_job(
          session, session->state == FTP_FILE_READ ? FTP_READ : FTP_DIRNEXT);
      break;
    case FTP_FINISH:
      if (session->file) {
        start_storage_job(session, FTP_CLOSE);
        break;
      }
      if (session->dir) {
        start_storage_job(session, FTP_DIRCLOSE);
        break;
      }
      if (session->transfer_acked == session->transfer_queued &&
          session->io.close_data(session->io.ctx, false)) {
        session->connected = false;
        session->io.unlisten(session->io.ctx);
        session->passive_port = 0;
        enqueue_event(session, FTP_EVENT_TRANSFER_DONE, 226);
        session->transfer_kind = FTP_TRANSFER_NONE;
        ++session->result.transfers;
        session->result.transferring = false;
        session->state = FTP_IDLE;
        queue_reply(session, "226 Transfer complete\r\n");
      }
      break;
    default:
      return false;
  }
  return true;
}

// A digest reads the whole file with no network backpressure. Starting each
// read one tick after the previous completion offers the single storage slot
// to every other session and the logger in between. Another session therefore
// waits for at most one such read, and a digest otherwise runs in storage time
// they leave idle; continuous transfers can slow it considerably.
static bool advance_hash(FtpSession *session) {
  switch (session->state) {
    case FTP_HASH_OPEN:
      start_storage_job(session, FTP_OPEN);
      break;
    case FTP_HASH_READ:
      if (session->hash_yield) {
        session->hash_yield = false;
        break;
      }
      start_storage_job(session, FTP_READ);
      break;
    case FTP_HASH_CLOSE:
      start_storage_job(session, FTP_CLOSE);
      break;
    default:
      return false;
  }
  return true;
}

static void check_session_deadlines(FtpSession *session, uint32_t now) {
  if (session->result.session && !session->dead && !session->closing &&
      now - session->last >= kIdleTimeoutMs && !session->result.transferring) {
    queue_reply(session, "421 Idle timeout\r\n");
    session->quit_pending = false;
    session->closing = true;
    begin_transfer_cleanup(session, 0);
  }
  if (session->passive_port && session->state == FTP_IDLE &&
      now - session->passive_at >= kPassiveTimeoutMs) {
    close_transfer_sockets(session);
  }
  if (session->result.transferring && session->state != FTP_CLEANUP &&
      ((!session->connected && !(session->uploading && session->upload_eof) &&
        now - session->passive_at >= kPassiveTimeoutMs) ||
       now - session->progress >= kTransferInactivityMs)) {
    ++session->result.aborts;
    begin_transfer_cleanup(session, session->connected ? 426 : 425);
  }
}

void ftp_tick(FtpSession *session, uint32_t now) {
  // Storage has its own native response deadline. Time spent waiting for it
  // is not client inactivity, including a peer session holding the shared SD.
  // Account before poll so a completed long job cannot immediately time out.
  if (session->storage_pending ||
      (session->storage_waiting && session->io.storage_busy &&
       session->io.storage_busy(session->io.fs_ctx))) {
    uint32_t waited = now - session->now;
    session->last += waited;
    session->progress += waited;
  }
  session->now = now;
  if (session->storage_pending) {
    if (session->io.poll(session->io.fs_ctx, &poll_result)) {
      complete_storage_job(session, &poll_result);
    }
  }
  if (session->state == FTP_IDLE && !session->storage_pending) {
    write_authorization(session, false);
  }
  if (!session->result.session && !session->storage_pending) {
    if (!session->result.running) {
      session->result.stopped = true;
    }
    return;
  }
  if (session->reply_length &&
      session->io.control(
          session->io.ctx, session->reply, session->reply_length)) {
    erase(session->reply, sizeof(session->reply));
    session->reply_length = 0;
  }
  check_session_deadlines(session, now);
  if (session->storage_pending) {
    return;
  }
  if (session->state == FTP_CLEANUP && !advance_cleanup(session)) {
    return;
  }
  if (session->state == FTP_IDLE) {
    write_authorization(session, false);
  }
  if (session->quit_pending && session->state == FTP_IDLE &&
      !session->reply_length && !session->dead) {
    session->quit_pending = false;
    close_transfer_sockets(session);
    session->closing = true;
    queue_reply(session, "221 Goodbye\r\n");
  }
  if (ftp_session_done(session)) {
    if (session->result.session) {
      enqueue_event(session, FTP_EVENT_DISCONNECTED, 0);
    }
    session->result.session = false;
    session->result.authenticated = false;
    if (!session->result.running) {
      session->result.stopped = true;
    }
    return;
  }
  if (session->reply_length || session->dead || session->closing) {
    return;
  }
  // A handler reports whether it recognized the original state, even if it
  // could not progress. Never advance a second state in the same tick.
  if (advance_upload(session, now) || advance_metadata(session) ||
      advance_hash(session)) {
    return;
  }
  advance_download(session);
}
