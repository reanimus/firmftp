// Host-only real-socket adapter for the actual portable FTP state machine.
// Binds loopback, confines reads with openat/O_NOFOLLOW, upload tests write
// only inside their disposable export. Socket send acceptance simulates ACK
// here; actual ACK accounting is separately tested through the raw lwIP
// binding. Not linked into native payload.
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "ftp.h"
#include "ftp_time.h"
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <time.h>
#include <unistd.h>

typedef struct {
  FtpSession ftp;
  int ctrl;
  int data;
  int listener;
  int file;
  int source;
  int root;
  DIR *dir;
  uint32_t offset;
  uint32_t fat_time;
  FtpOp op;
  char path[FTP_PATH], temporary[FTP_PATH];
  uint8_t pending[FTP_CHUNK];
  size_t pending_n;
  unsigned delay;
  bool ctrl_failed;
  bool data_failed;
} Client;

static Client clients[32];
static uint32_t millis(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint32_t)((uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static int nb(int fd) {
  if (fd >= 0) {
    fcntl(fd, F_SETFL, O_NONBLOCK);
  }
  return fd;
}

static int listen_port(unsigned port, unsigned *actual) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) {
    return -1;
  }
  int yes = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  struct sockaddr_in a = {.sin_family = AF_INET,
                          .sin_port = htons((uint16_t)port),
                          .sin_addr = {htonl(INADDR_LOOPBACK)}};
  if (bind(fd, (void *)&a, sizeof(a)) || listen(fd, 16)) {
    close(fd);
    return -1;
  }
  socklen_t n = sizeof(a);
  getsockname(fd, (void *)&a, &n);
  *actual = ntohs(a.sin_port);
  return nb(fd);
}

static bool output(Client *c, bool is_data, const void *p, size_t n) {
  int fd = is_data ? c->data : c->ctrl;
  if (fd < 0) {
    return false;
  }
  ssize_t k = send(fd, p, n, 0);
  if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
    return false;
  }
  if (k < 0 && (errno == EPIPE || errno == ECONNRESET || errno == ENOTCONN)) {
    // Normal peer loss is delivered after ftp_tick, not as a fake send success
    // or reentrant protocol callback. A sibling session must remain usable.
    if (is_data) {
      c->data_failed = true;
    } else {
      c->ctrl_failed = true;
    }
    return false;
  }
  // Small writes on loopback with bounded sndbuf are atomic in these fixtures;
  // fail loudly rather than testing a replacement buffered protocol engine.
  if (k != (ssize_t)n) {
    perror("short host adapter send");
    exit(3);
  }
  return true;
}

static bool control(void *ctx, const void *p, size_t n) {
  return output(ctx, false, p, n);
}

static bool data(void *ctx, const void *p, size_t n) {
  return output(ctx, true, p, n);
}

static void unlisten(void *ctx) {
  Client *c = ctx;
  if (c->listener >= 0) {
    close(c->listener);
  }
  c->listener = -1;
}

static bool data_close(void *ctx, bool abort) {
  (void)abort;
  Client *c = ctx;
  if (c->data >= 0) {
    close(c->data);
  }
  c->data = -1;
  return true;
}

static uint16_t passive(void *ctx, uint16_t first, uint16_t last) {
  Client *c = ctx;
  for (unsigned p = first; p <= last; ++p) {
    unsigned actual;
    c->listener = listen_port(p, &actual);
    if (c->listener >= 0) {
      return (uint16_t)actual;
    }
  }
  return 0;
}

static bool begin(void *ctx, FtpOp op, const char *path) {
  Client *c = ctx;
  assert(!c->op);
  c->op = op;
  if (path != c->path) {
    strcpy(c->path, path);
  }
  c->delay = 2;
  return true;
}

static bool seek_file(void *ctx, uint32_t offset) {
  Client *c = ctx;
  c->offset = offset;
  return begin(ctx, FTP_SEEK, c->path);
}

static bool open_upload(void *ctx, const char *path, uint32_t offset) {
  Client *c = ctx;
  c->offset = offset;
  return begin(ctx, FTP_DIRECT_OPEN, path);
}

static bool set_time(void *ctx, const char *path, uint32_t timestamp) {
  Client *c = ctx;
  c->fat_time = timestamp;
  return begin(ctx, FTP_SET_TIME, path);
}

static bool upload(void *ctx,
                   FtpOp op,
                   const char *path,
                   const char *temp,
                   const uint8_t *p,
                   size_t n) {
  Client *c = ctx;
  assert(n <= FTP_CHUNK);
  strcpy(c->temporary, temp);
  memcpy(c->pending, p, n);
  c->pending_n = n;
  return begin(ctx, op, path);
}

static bool manage(void *ctx, FtpOp op, const char *from, const char *to) {
  Client *c = ctx;
  strcpy(c->temporary, to);
  return begin(ctx, op, from);
}

static int lookup(Client *c, char leaf[FTP_PATH]) {
  char canonical[FTP_PATH];
  if (!ftp_path("/", c->path, canonical) || strcmp(canonical, c->path)) {
    return -1;
  }
  int fd = dup(c->root);
  char path[FTP_PATH];
  strcpy(path, c->path + 1);
  char *p = path;
  if (!*p) {
    strcpy(leaf, ".");
    return fd;
  }
  for (;;) {
    char *slash = strchr(p, '/');
    if (!slash) {
      strcpy(leaf, p);
      return fd;
    }
    *slash = 0;
    int next = openat(fd, p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    close(fd);
    if (next < 0) {
      return -1;
    }
    fd = next;
    p = slash + 1;
  }
}

static int fs_error(int e) {
  if (e == ENOENT || e == ENOTDIR) {
    return FTP_UPLOAD_MISSING;
  }
  if (e == EACCES || e == EPERM || e == ELOOP || e == EROFS) {
    return FTP_FS_DENIED;
  }
  if (e == EMFILE || e == ENFILE || e == EBUSY) {
    return FTP_FS_BUSY;
  }
  return 1;
}

static bool poll_fs(void *ctx, FtpFsResult *r) {
  Client *c = ctx;
  if (!c->op || c->delay--) {
    return false;
  }
  memset(r, 0, sizeof(*r));
  FtpOp op = c->op;
  c->op = FTP_FS_NONE;
  char leaf[FTP_PATH];
  int parent = -1;
  if (op == FTP_DIRECT_OPEN || op == FTP_SET_TIME || op == FTP_STAT ||
      op == FTP_OPEN || op == FTP_SOURCE_OPEN || op == FTP_DIROPEN ||
      op == FTP_UPLOAD_CREATE || op == FTP_UPLOAD_PUBLISH ||
      op == FTP_UPLOAD_DROP || op == FTP_MKDIR || op == FTP_DELETE ||
      op == FTP_RMDIR || op == FTP_RENAME) {
    parent = lookup(c, leaf);
    if (parent < 0) {
      r->error = fs_error(errno);
      return true;
    }
  }
  struct stat st;
  switch (op) {
    case FTP_DIRECT_OPEN: {
      c->file = openat(parent,
                       leaf,
                       O_WRONLY | O_NOFOLLOW | (c->offset ? 0 : O_CREAT),
                       0600);
      if (c->file < 0) {
        r->error = errno == ENOENT ? FTP_UPLOAD_MISSING : FTP_FS_DENIED;
        break;
      }
      if (fstat(c->file, &st) || !S_ISREG(st.st_mode)) {
        r->error = FTP_FS_DENIED;
      } else if (flock(c->file, LOCK_EX | LOCK_NB)) {
        r->error = FTP_FS_BUSY;
      } else if (c->offset > (uint64_t)st.st_size) {
        r->error = FTP_UPLOAD_RANGE;
      } else if (!c->offset && ftruncate(c->file, 0)) {
        r->error = 1;
      } else if (lseek(c->file, c->offset, SEEK_SET) < 0) {
        r->error = 1;
      }
      if (r->error) {
        close(c->file);
        c->file = -1;
      }
      break;
    }
    case FTP_UPLOAD_TRUNCATE:
      r->error = ftruncate(c->file, lseek(c->file, 0, SEEK_CUR));
      break;
    case FTP_SET_TIME: {
      int64_t utc;
      if (!ftp_fat_utc(
              c->fat_time, c->ftp.config->timezone_offset_minutes, &utc) ||
          fstatat(parent, leaf, &st, AT_SYMLINK_NOFOLLOW) ||
          (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))) {
        r->error = FTP_FS_DENIED;
        break;
      }
      struct timespec times[2] = {{.tv_nsec = UTIME_OMIT},
                                  {.tv_sec = (time_t)utc, .tv_nsec = 0}};
      r->error = utimensat(parent, leaf, times, AT_SYMLINK_NOFOLLOW)
                     ? FTP_FS_DENIED
                     : 0;
      break;
    }
    case FTP_STAT:
      if (fstatat(parent, leaf, &st, AT_SYMLINK_NOFOLLOW)) {
        r->error = fs_error(errno);
      } else if ((!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode)) ||
                 st.st_size > UINT32_MAX) {
        r->error = FTP_FS_DENIED;
      } else {
        r->size = (uint32_t)st.st_size;
        r->directory = S_ISDIR(st.st_mode);
        r->has_time = true;
        r->modified = st.st_mtime;
        r->read_only = !(st.st_mode & 0222);
        r->has_clock = true;
        r->observed_at = time(NULL);
      }
      break;
    case FTP_OPEN:
      c->file = openat(parent, leaf, O_RDONLY | O_NOFOLLOW);
      if (c->file < 0) {
        r->error = fs_error(errno);
      } else if (flock(c->file, LOCK_SH | LOCK_NB)) {
        close(c->file);
        c->file = -1;
        r->error = FTP_FS_BUSY;
      }
      break;
    case FTP_SOURCE_OPEN:
      c->source = openat(parent, leaf, O_RDONLY | O_NOFOLLOW);
      if (c->source < 0) {
        r->error = 1;
      }
      break;
    case FTP_SEEK:
      r->error = lseek(c->file, c->offset, SEEK_SET) < 0;
      break;
    case FTP_SOURCE_CLOSE:
      r->error = close(c->source);
      c->source = -1;
      break;
    case FTP_DIROPEN: {
      int fd = openat(parent, leaf, O_RDONLY | O_NOFOLLOW | O_DIRECTORY);
      c->dir = fd >= 0 ? fdopendir(fd) : NULL;
      if (!c->dir) {
        int e = errno;
        if (fd >= 0) {
          close(fd);
        }
        r->error = fs_error(e);
      }
      break;
    }
    case FTP_READ:
    case FTP_SOURCE_READ: {
      ssize_t n = read(op == FTP_SOURCE_READ ? c->source : c->file,
                       r->data,
                       sizeof(r->data));
      if (n < 0) {
        r->error = 1;
      } else {
        r->bytes = (uint32_t)n;
      }
      break;
    }
    case FTP_DIRNEXT: {
      errno = 0;
      struct dirent *e = readdir(c->dir);
      if (!e) {
        r->end = true;
        r->error = errno;
        break;
      }
      if (strlen(e->d_name) >= sizeof(r->name) ||
          fstatat(dirfd(c->dir), e->d_name, &st, AT_SYMLINK_NOFOLLOW) ||
          (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))) {
        break;
      }
      strcpy(r->name, e->d_name);
      r->size = (uint32_t)st.st_size;
      r->directory = S_ISDIR(st.st_mode);
      r->has_time = true;
      r->modified = st.st_mtime;
      r->read_only = !(st.st_mode & 0222);
      r->has_clock = true;
      r->observed_at = time(NULL);
      break;
    }
    case FTP_UPLOAD_CREATE: {
      const char *temp = strrchr(c->temporary, '/') + 1;
      assert(ftp_upload_temp_name(temp));
      c->file =
          openat(parent, temp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
      if (c->file < 0) {
        r->error = errno == EEXIST ? FTP_UPLOAD_EXISTS : 1;
      }
      break;
    }
    case FTP_UPLOAD_WRITE: {
      ssize_t n = write(c->file, c->pending, c->pending_n);
      if (n < 0) {
        r->error = 1;
      } else {
        r->bytes = (uint32_t)n;
      }
      break;
    }
    case FTP_UPLOAD_SYNC:
      r->error = fsync(c->file);
      break;
    case FTP_UPLOAD_PUBLISH: {
      const char *temp = strrchr(c->temporary, '/') + 1;
      // Host adapter uses POSIX atomic replacement. Native backup/rollback and
      // FatFs sharing semantics have separate tests against the actual code.
      if (renameat(parent, temp, parent, leaf) || fsync(parent)) {
        r->error = 1;
      }
      break;
    }
    case FTP_MKDIR:
      r->error = mkdirat(parent, leaf, 0700) ? FTP_FS_DENIED : 0;
      break;
    case FTP_DELETE:
    case FTP_RMDIR:
      if (fstatat(parent, leaf, &st, AT_SYMLINK_NOFOLLOW) ||
          (op == FTP_DELETE ? !S_ISREG(st.st_mode) : !S_ISDIR(st.st_mode))) {
        r->error = FTP_FS_DENIED;
      } else if (unlinkat(parent, leaf, op == FTP_RMDIR ? AT_REMOVEDIR : 0)) {
        r->error = FTP_FS_DENIED;
      }
      break;
    case FTP_RENAME: {
      char target[FTP_PATH];
      strcpy(c->path, c->temporary);
      int to = lookup(c, target);
      if (to < 0) {
        r->error = FTP_FS_DENIED;
      } else {
        if (!fstatat(to, target, &st, AT_SYMLINK_NOFOLLOW)) {
          r->error = FTP_UPLOAD_EXISTS;
        } else if (errno != ENOENT || renameat(parent, leaf, to, target)) {
          r->error = FTP_FS_DENIED;
        }
        close(to);
      }
      break;
    }
    case FTP_UPLOAD_DROP:
      r->error = unlinkat(parent, strrchr(c->temporary, '/') + 1, 0);
      break;
    case FTP_CLOSE:
      r->error = c->ftp.uploading && c->ftp.config->direct_uploads
                     ? fsync(c->file)
                     : 0;
      if (close(c->file)) {
        r->error = 1;
      }
      c->file = -1;
      break;
    case FTP_DIRCLOSE:
      r->error = closedir(c->dir);
      c->dir = NULL;
      break;
    default:
      r->error = 1;
  }
  if (parent >= 0) {
    close(parent);
  }
  return true;
}

static volatile sig_atomic_t quit;
static void stop(int s) {
  (void)s;
  quit = 1;
}

int main(int argc, char **argv) {
  assert(argc == 3 || argc == 4);
  unsigned limit = (unsigned)atoi(argv[2]);
  assert(limit && limit <= 32);
  signal(SIGPIPE, SIG_IGN);
  signal(SIGTERM, stop);
  signal(SIGINT, stop);
  FtpConfig config = {.user = "tester",
                      .password = "test-only-password",
                      .first = 51000,
                      .last = 51255,
                      .sessions = (uint16_t)limit};
  if (argc == 4) {
    config.writes = true;
    config.unlocked =
        !strcmp(argv[3], "unlocked") || !strcmp(argv[3], "direct");
    config.direct_uploads = !strcmp(argv[3], "direct");
  }
  unsigned port;
  int listener = listen_port(0, &port);
  assert(listener >= 0);
  config.port = (uint16_t)port;
  for (unsigned i = 0; i < limit; ++i) {
    Client *c = &clients[i];
    c->ctrl = c->data = c->listener = c->file = c->source = -1;
    c->root = open(argv[1], O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    assert(c->root >= 0);
    FtpIo io = {.ctx = c,
                .fs_ctx = c,
                .begin = begin,
                .poll = poll_fs,
                .control = control,
                .data = data,
                .listen = passive,
                .unlisten = unlisten,
                .close_data = data_close,
                .upload = upload,
                .manage = manage,
                .seek = seek_file,
                .set_time = set_time,
                .open_upload = open_upload};
    ftp_init(&c->ftp, &config, &io);
    c->ftp.address[0] = 127;
    c->ftp.address[3] = 1;
  }
  printf("%u\n", port);
  fflush(stdout);
  while (!quit) {
    int incoming = nb(accept(listener, NULL, NULL));
    if (incoming >= 0) {
      unsigned i;
      for (i = 0; i < limit; ++i) {
        if (clients[i].ctrl < 0 && ftp_accept(&clients[i].ftp, millis())) {
          clients[i].ctrl = incoming;
          break;
        }
      }
      if (i == limit) {
        const char msg[] = "421 Session limit reached\r\n";
        send(incoming, msg, sizeof(msg) - 1, 0);
        close(incoming);
      }
    }
    for (unsigned i = 0; i < limit; ++i) {
      Client *c = &clients[i];
      if (c->listener >= 0) {
        int fd = nb(accept(c->listener, NULL, NULL));
        if (fd >= 0) {
          c->data = fd;
          unlisten(c);
          ftp_connected(&c->ftp);
        }
      }
      ftp_tick(&c->ftp, millis());
      if (c->ctrl_failed) {
        c->ctrl_failed = false;
        ftp_control_lost(&c->ftp);
      }
      if (c->data_failed) {
        c->data_failed = false;
        ftp_data_lost(&c->ftp);
      }
      if (c->ftp.transfer_queued > c->ftp.transfer_acked) {
        ftp_acked(&c->ftp,
                  (size_t)(c->ftp.transfer_queued - c->ftp.transfer_acked));
      }
      if (c->ctrl >= 0 && !c->ftp.closing && !c->ftp.dead &&
          !c->ftp.reply_length) {
        uint8_t b[1];
        ssize_t n = recv(c->ctrl, b, sizeof(b), 0);
        if (n == 1) {
          assert(ftp_feed(&c->ftp, b, 1) == 1);
        } else if (!n || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
          ftp_control_lost(&c->ftp);
        }
      }
      if (c->data >= 0 && c->ftp.state == FTP_UPLOAD_RECEIVING &&
          !c->ftp.chunk_length && !c->ftp.storage_pending &&
          !c->ftp.upload_eof) {
        uint8_t bytes[FTP_CHUNK];
        ssize_t n = recv(c->data, bytes, sizeof(bytes), MSG_PEEK);
        if (n > 0) {
          size_t used = ftp_upload_receive(&c->ftp, bytes, (size_t)n);
          // Like the native receive ring, retain any unconsumed suffix. ASCII
          // decoding may reserve a byte for a CR held from the previous chunk.
          if (used) {
            assert(recv(c->data, bytes, used, 0) == (ssize_t)used);
          }
        } else if (!n) {
          ftp_upload_eof(&c->ftp);
        } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
          ftp_data_lost(&c->ftp);
        }
      }
      if (c->ctrl >= 0 && ftp_session_done(&c->ftp)) {
        close(c->ctrl);
        c->ctrl = -1;
      }
    }
    struct timespec pause = {0, 50000};
    nanosleep(&pause, NULL);
  }
  close(listener);
  for (unsigned i = 0; i < limit; ++i) {
    Client *c = &clients[i];
    ftp_stop(&c->ftp);
    while (!c->ftp.result.stopped) {
      ftp_tick(&c->ftp, millis());
    }
    if (c->ctrl >= 0) {
      close(c->ctrl);
    }
    close(c->root);
  }
  return 0;
}
