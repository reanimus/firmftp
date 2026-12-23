# FTP and SD storage

The server uses IPv4 passive FTP on the configured port. FTP is plaintext and
intended for trusted LANs. There is no anonymous account or compiled-in password.
The configured 1–32 sessions each own one control connection, passive listener,
transfer, directory handle and up to two file handles for staged upload resume. Four sessions are enabled by the template;
32-session hardware performance is not established.

## Supported protocol

`USER PASS QUIT NOOP SYST FEAT PWD CWD CDUP TYPE MODE STRU PASV EPSV LIST NLST RETR
SIZE STOR APPE ABOR MKD RMD DELE RNFR RNTO REST MLSD MLST MDTM MFMT OPTS ALLO HASH
XSHA256` are implemented.
XCWD/XPWD/XCUP/XMKD/XRMD are directory-command aliases. Files support binary
`TYPE I`/`L 8` and text `TYPE A`/`A N` (the initial default). TYPE/MODE/STRU parameter
keywords are case-insensitive; filenames/passwords are not case-folded by the
parser. Only `MODE S` and `STRU F` are accepted. ALLO returns 202 because
preallocation is unnecessary; it does not reserve space. EPSV is IPv4, including
EPSV 1. Unsupported features return negative replies, including active PORT/EPRT,
TLS and SITE. Command names are letters; digits may follow the first character
(XSHA256). No complete FTP
conformance claim is made. LIST dates use actual FAT local dates; unknown dates
are shown as `??? ?? ????`. MDTM is query-only.
ABOR accepts ordinary commands and Telnet IP/DM framing. A bounded incremental
Telnet decoder refuses all DO/WILL options with WONT/DONT, consumes WONT/DONT and
two-byte commands, and skips at most 1,088 bytes of subnegotiation. IAC IAC decodes
to one byte before UTF-8 validation (0xff is not valid UTF-8). It does not implement
Telnet interrupt scheduling or discard arbitrary application input on a SYNCH.
Synthetic TCP tests cover urgent-marked DM through the actual lwIP receive path;
Transmit cancellation/resume is covered, but its exact TCP urgent framing was
not captured.
Framing bytes and option refusals follow
[RFC 854](https://www.rfc-editor.org/rfc/rfc854.txt); this is a bounded FTP
compatibility decoder, not a general Telnet terminal implementation.

QUIT waits for the outstanding operation and its terminal reply, then sends 221.
It stops accepting subsequent commands while allowing transfer data to finish.
Existing transfer inactivity deadlines still apply. ABOR, control loss and local
shutdown retain cancellation semantics. This is not full ordered pipelining.
When closing after a final reply (QUIT, malformed input or the login-attempt
limit), buffered trailing control bytes are discarded with their TCP receive credit.
This permits an orderly FIN without lwIP resetting the socket and discarding
the reply. Those trailing commands are never executed.
LIST/NLST arguments remain literal paths, including names such as `-al`; no shell
options or wildcard expansion are supported. LIST/NLST on a regular file returns
one entry using its basename; on a directory it returns the directory contents.
MLSD remains directory-only; MLST describes one object without a data connection.

LIST modes are synthetic application access hints: files are `-rw-rw-rw-` when
writes are enabled and locally unlocked and the FAT read-only bit is clear,
otherwise `-r--r--r--`. Directories are `drwxrwxrwx` when unlocked/writable and
`dr-xr-xr-x` otherwise; FAT's read-only bit is not a directory access permission.
These bits do not promise success when a file is busy, the card is physically
write-protected or later I/O fails. FAT has no POSIX owner/group permissions.
Names with spaces, hyphens and non-ASCII text remain present and unmodified.

LIST uses FAT local time via the configured UTC offset. Dates within the previous
183 days (and at most one hour into the future for clock skew) display `Mon DD
HH:MM`; older/future dates use `Mon DD  YYYY`. The existing once-per-second RTC
sample supplies current UTC without extra I/O in the listing path. An unavailable
RTC retains explicit years; unavailable file dates show `??? ?? ????`.
Prefer MDTM/MLST/MLSD UTC metadata for precise timestamps.

Control input is a bounded byte stream: split CRLF, LF-only endings and multiple
commands are handled. After Telnet decoding, embedded NUL/control bytes, bare CR
followed by a non-LF byte, invalid UTF-8 and overlong lines are rejected. Limits:
1,087-byte command text (excluding CRLF), 1,023-byte UTF-8 virtual path, three failed logins, five-minute
idle control timeout, 15-second passive setup timeout and 60-second transfer
inactivity timeout. Control-idle and transfer-inactivity clocks exclude outstanding
storage work and commands blocked behind another storage owner. Idle clients,
network-only waits and the passive setup deadline retain normal limits.
[Whole-file storage operations](STORAGE-TIMEOUTS.md) have a separate ten-minute
response budget. Healthy service and progressing transfers have no total
lifetime cap. The passive setup deadline also closes an accepted data connection
that has not yet been used by a transfer command; open a new PASV/EPSV connection
after it expires. Excess clients receive 421, or a reset if no reply resources remain.
A transfer whose passive data connection never opens fails with 425; a stalled
established transfer fails with 426.

Host pressure checks exercise the actual raw lwIP binding with two configured
sessions: retained/refused control input, excess-client rejection, one-session
reset isolation, receive-credit restoration and idle 421 delivery under send
backpressure. Exhausting the TCP-segment pool during data close verifies lwIP's
deferred FIN retry and detached callback ownership; final pool counts return to
zero after teardown. Portable tests separately cover invalid ACK accounting and
close retries through success or inactivity timeout. This is correctness coverage,
not a maximum-session performance claim.

When lwIP cannot allocate a TCP connection, it may call accept with no PCB.
Both control and passive accept callbacks handle that notification without
reading/aborting a nonexistent connection. The listener survives for a later SYN;
no FTP session or data connection is claimed on allocation failure. The raw-lwIP
host test exhausts the actual PCB pool and verifies subsequent connections work.

Passive data must originate from the control peer's IPv4 address. Keep the host
network interface unchanged during a transfer; moving from Wi-Fi to Ethernet can
change that address. Listeners are authenticated, single-use, expire when unused,
and close on link/IP loss before service reopens with a valid interface.

PASV and EPSV share a round-robin cursor across sessions. The first pass
prefers unused ports. If none are free, a passive data listener may reuse
a local port whose only connections are in `TIME_WAIT`. lwIP still matches
delayed packets against the old address and port pairs before consulting
listeners. Clients should use a fresh source port for each data connection.
The server never reuses a listening, bound, active or still-closing port.
It replies `425 No passive port available` if it cannot open a listener.
TCP timers and lwIP's normal reclamation of old connections under memory
pressure remain unchanged.

## Decision: parallel sessions, no general command pipelining

Use independent FTP control sessions for concurrent transfers, with
one outstanding operation per session. Do not advertise general ordered command
pipelining. Correctly parsing split commands or multiple commands in one TCP read
does not promise to queue arbitrary operations until earlier ones finish.

During an active operation, ABOR requests cancellation (subject to the storage
commit/drain rules below), QUIT waits for the operation and its terminal reply
before 221, and NOOP may reply immediately. Other validly parsed commands receive
450 while busy. STAT is not implemented. This deliberately preserves responsive
cancellation rather than adopting a queue that defers every command.

[RFC 959 §5.4](https://www.rfc-editor.org/rfc/rfc959.html#section-5.4) describes
alternating commands/replies, including waiting for transfer completion, with
exceptions for commands usable during transfers.
[RFC 1123 §4.1.2.10](https://www.rfc-editor.org/rfc/rfc1123.html#section-4.1.2.10)
requires stream parsing independent of TCP read boundaries;
[§4.1.3.3](https://www.rfc-editor.org/rfc/rfc1123.html#section-4.1.3.3) tolerates
servers that accept and defer ABOR/STAT during transfers. Neither establishes a
general ordered-command queue. [Bernstein's recommendation](https://cr.yp.to/ftp/pipelining.html)
offers a stronger pipelining contract and advises clients to use it only when
advertised; his preference to omit ABOR is not our compatibility policy.

Transmit uses ABOR for cancellation and independent sessions for concurrent
transfers. These workflows do not require general pipelining; they do not
establish behavior for every client.
Reconsider a bounded ordered queue only with a concrete client need and tests
for reply ordering, backpressure, cancellation and queue exhaustion. Preserve
working cancellation and do not advertise Bernstein's experimental greeting
without implementing its guarantees.

## Text transfers

`TYPE A` and `TYPE A N` use LF line endings on SD. Downloads encode every local
LF as CRLF and every literal CR as CR-NUL. Uploads decode CRLF to LF and CR-NUL
to CR, even across receive/chunk boundaries. A bare LF is accepted; an unmatched
CR (including one at EOF) is preserved. No final newline is added. Other bytes,
including NUL and UTF-8/high-bit bytes, pass unchanged; there is no character-set
transcoding. A CRLF file already on SD contains a literal CR plus an LF under
this convention, so its ASCII download contains CR-NUL followed by CRLF. Use
binary mode when existing bytes/line endings must be preserved exactly.

`SIZE` in ASCII mode returns 550 rather than reading the entire file to count
converted bytes. This does not mean the file cannot be transferred. `REST`
requires binary `TYPE I` or `L 8`; in ASCII mode even `REST 0` returns 504. TYPE
changes consume any previous restart marker, as do other intervening commands.
`SIZE` in binary mode and MLST/MLSD Size describe stored bytes. These choices
avoid treating an offset in the converted stream as an offset into the SD file.

Conversion is bounded: at most 1024 stored bytes are read/written per job and
at most 1024 bytes are sent per socket call. A read can expand into a 2048-byte
session buffer; an upload retains at most one pending CR. Receive-window credit
tracks consumed network bytes and is released after the corresponding converted
bytes are written, including the pending CR at EOF. Upload completion still
requires sync/close/publication; download completion requires acknowledgment of
every converted byte. The direct/staged authorization and cancellation rules
apply equally to ASCII transfers.

Upload EOF reaches the core only after all bytes buffered by the TCP adapter have
been handed off. A later data-socket error does not cancel the remaining writes,
truncation, sync, close or publication; successful storage completion still earns
226. A reset before this boundary remains an interrupted transfer. Storage errors,
ABOR, control loss and shutdown retain their existing failure/cancellation rules,
and storage progress still has a deadline. EOF alone is not durable completion.

Sources: [RFC 959 §3.1.1.1](https://www.rfc-editor.org/rfc/rfc959.html#section-3.1.1.1),
[RFC 854 NVT](https://www.rfc-editor.org/rfc/rfc854.html), and
[RFC 3659 §4.2](https://www.rfc-editor.org/rfc/rfc3659.html#section-4.2).
Both upload modes have host coverage; native staged ASCII remains unverified.
See [supported configurations](RELEASE.md).

## Paths and uploads

Every operation uses one shared normalizer. FTP `/` maps to the configured SD
root; escaping `..`, another drive, ambiguous FAT trailing-dot/space forms and
invalid separators are rejected. Strict UTF-8 names are supported; spaces
and literal `%` are preserved without Unicode normalization. Malformed UTF-8,
ASCII/C1 control characters and invalid FAT punctuation are rejected. Native FatFs
already uses UTF-8 APIs and Unicode long names; CP437 only describes short-name
conversion. Each component supports up to 255 UTF-16 code units (up to 765 UTF-8
bytes); the complete virtual path supports 1,023 UTF-8 bytes including its leading
slash. Staged uploads also need room for their 12-byte temporary leaf within that
limit. Invalid/unrepresentable listing names are skipped and counted. File logs
preserve UTF-8; the bitmap console replaces each non-ASCII byte with `?`. There are no SD symbolic links. FTP always shares the whole SD; legacy `export_root` values are ignored.

Uploads require authenticated login and the selected write policy. With
`write_protect=1`, a local UI unlock is required. With `write_protect=0`, writes
are automatically allowed; legacy `allow_writes` remains a fallback when the new
key is absent. Protect files action immediately rejects new mutating commands
across all sessions. Already accepted operations retain authorization through
write/sync/close/publication or cancellation cleanup, including jobs waiting for
another storage owner. RNFR alone does not authorize a later RNTO after relock.
Allow changes can unlock again without reconnecting; reconnect relocks protected
sessions. Existing files may be replaced; directories may not.
`upload_mode=staged` is the default, including when omitted. In this mode,
concurrent uploads publish serially: the last successful completion wins.
`upload_mode=direct` enables conventional in-place uploads and reboot resume;
see below. Both modes retain the same authentication and write-protection policy.
Saving protection or upload mode in Settings applies to new operations immediately.
Each accepted STOR captures its mode in both the protocol and storage adapter;
subsequent saves cannot change its write, sync, truncate, publication or cleanup
behavior. Existing connections use the new mode for their next upload.


Each staged upload exclusively creates `Fxxxxxxx.TMP` in its destination directory,
writes bounded chunks, then checks sync and close. If the destination exists, the
serialized ARM9 commit moves it to an unused `Bxxxxxxx.TMP`, moves the completed
upload into place, then removes the backup before replying 226. Readers and other
metadata jobs cannot interleave this commit. An interrupted pre-commit transfer
leaves the original unchanged. If publication fails with the final name definitely
absent, rollback attempts to restore the old name. Ambiguous errors preserve the
remaining temporary/backup names and return failure, even if publication occurred.

Both reserved 8.3 namespaces are hidden from FTP; matching pre-existing files are
never adopted or deleted. Cleanup removes only the exact temporary created by a
live transfer, or the backup created by that serialized commit. There is no startup
wildcard cleanup. FAT replacement is not power-loss atomic: after a crash or I/O
failure the old contents may remain under the backup name. Inspect retained
`Fxxxxxxx.TMP`/`Bxxxxxxx.TMP` locally before recovering or removing them.

## Direct uploads and recovery across reboot

With `upload_mode=direct`, STOR opens the requested filename with a FatFs writer
lock. STOR without a nonzero REST offset truncates/replaces its existing contents
at open. Interrupted uploads, ABOR, control loss, link loss and graceful START
shutdown retain the bytes written under that name. Partial files survive normal
shutdown/reboot without a journal or ownership guessing. Clients query SIZE and
resume using REST/STOR; final sync/close is still required before 226.

The writer lock prevents simultaneous readers, writers, deletion, rename and
MFMT of that file, including short-name aliases. Directory ancestor protections
remain in force. Metadata queries may reflect the last synced size while a writer
is active; resume after its handle has closed. A nonzero restart offset is checked
again after acquiring the writer lock and cannot extend a shorter/replaced file.
On successful completion, the suffix is truncated at the new endpoint. On failure
while resuming inside a file, untouched old suffix bytes may remain.

Direct uploads sync accumulated writes every five seconds during progress and
again on final completion; normal cancellation closes/syncs the file. Sync/close
errors return failure and never trigger automatic deletion. Power loss can still
lose unsynced data or damage FAT metadata; this is not crash-atomic storage.
Interrupted overwrites do not restore the original contents. Use staged mode when
preserving the old destination is required, or a client-managed `.part` name and
rename workflow. No startup scans or automatic partial-file cleanup are needed.

## Resume and metadata

`REST <decimal offset>` applies once to the immediately following RETR or STOR;
any intervening command clears it. Binary mode is required for the transfer.
Offsets beyond the file size or FAT file limit are refused with 554; EOF is valid.
RETR seeks without transmitting the prefix. In staged mode, STOR copies the existing prefix into
its exclusive staging file in bounded chunks, then appends incoming bytes and
uses the existing synchronized replacement commit. Missing nonzero-offset sources
are refused. The old destination survives cancellation and pre-commit failures.
An offset inside a file replaces its entire suffix; REST 0 is an ordinary upload.

`APPE <path>` is STOR at the destination's current size. It creates a missing
file, refuses directories and the root, and needs the same write authorization
as STOR. A preceding REST is consumed and ignored. Unlike REST, APPE also works
in `TYPE A`: the existing bytes are kept as stored and only the new data is
converted. The server reads the size and then opens the file, so a client
appending to a file that another session is changing should expect the same
outcome as SIZE followed by REST/STOR. In staged mode the whole existing file
is first copied into the staging file, with the cost described below; in
direct mode the file is opened for writing at its end, and that open rechecks
the offset while holding the writer lock.

In staged mode, incomplete staging files are still removed on cancellation. REST resumes from an
existing, published file; it does not recover hidden temporary files or preserve
newly received partial uploads across disconnects. Clients must ensure the stored
prefix matches their local file. Copying a large prefix costs SD reads/writes and
can require increasing the client's timeout before new network data flows.
`received`, `written`, and `synced` count incoming payload; `prefix_copied` separately
counts filesystem-written resume-prefix bytes, including partial failed writes.

FEAT advertises EPSV, PASV, SIZE, REST STREAM, MDTM, MFMT, UTF8, `HASH SHA-256*;`,
XSHA256 and MLST with Type/Size/Modify/Perm facts, all enabled by default.
MLSD lists a directory; MLST describes one path (default current directory).
`OPTS MLST Type;Size;Modify;Perm;` selects facts per session; unknown facts are ignored,
empty selection is allowed, malformed selection leaves previous settings intact.
Directory entries omit Size; unavailable times omit Modify. MDTM returns 550 if
there is no valid timestamp. `OPTS UTF8 ON` succeeds; UTF8 OFF is unsupported.

`Perm` describes the current user's access for new commands. With writes locked
or disabled, files report `r` (retrieve), directories `el` (enter/list). When
unlocked, regular files report `adfrw` (append/delete/rename/retrieve/store), directories
`cdeflmp` (create files/delete self/enter/rename/list/create directories/delete
children). The export root reports `celmp`, never deletion or rename of itself.
FAT read-only files report `fr` when unlocked: rename remains allowed, but append,
delete and overwrite do not. Read-only directories omit `d` while retaining access
to their children.

These [RFC 3659 permissions](https://www.rfc-editor.org/rfc/rfc3659.html#section-7.5.5)
are advisory. Directory emptiness, active locks, available space and storage errors
are checked when a command executes; listings do not scan each child directory.
Refreshing MLST/MLSD reflects Allow changes / Protect files immediately; clients
may cache previous listings. An accepted operation's retained write grant does
not affect these facts.

FAT stores local time without a timezone at two-second resolution. A named
`timezone` uses IANA rules for the date being converted; without one,
`timezone_offset_minutes` remains a fixed fallback (default UTC). This applies to
MDTM/Modify, LIST, MFMT and new timestamps. A repeated local hour maps to its
earlier UTC occurrence; a nonexistent local time is unknown. FAT cannot preserve
the original zone or disambiguate a repeated hour. See [timezone data](TIMEZONES.md).
The raw MCU RTC is read as UTC once per second. **Server → Sync time** sets it
using NTP and immediately updates the clock used for new FAT timestamps. It does
not rewrite existing timestamps or Nintendo's OS adjustment. Before synchronization,
new timestamps may be inaccurate. Invalid RTC/calendar values remain unknown.

`MFMT YYYYMMDDhhmmss[.fraction] path` sets modification time in UTC after the same
write authorization/unlock as STOR. It changes metadata only and preserves file
contents. The configured timezone converts to local FAT time; fractions and odd
seconds round down to FAT's two-second precision. Success returns the actual
stored value as `213 Modify=YYYYMMDDhhmmss; /path`. Invalid dates return 501;
unrepresentable dates, missing/invalid targets and locked writes are refused.
The export root cannot be retimestamped. File and ancestor locks are checked
explicitly because FatFs `f_utime` itself does not enforce sharing locks.

## Server-side SHA-256

`HASH <path>` and `XSHA256 <path>` return the SHA-256 of a stored file without
a data connection, so a client can verify an upload without downloading it
again. Both need a login but no write authorization, and both always hash the
stored bytes, as a `TYPE I` download would deliver them, whichever TYPE is
selected.

- `HASH` follows [draft-bryan-ftpext-hash-02](https://datatracker.ietf.org/doc/html/draft-bryan-ftpext-hash-02):
  `213 SHA-256 0-<last byte> <64 lowercase hex digits> <canonical path>`. The
  range is inclusive; an empty file reports `0-0`. SHA-256 is the only
  algorithm: `OPTS HASH` and `OPTS HASH SHA-256` reply `200 SHA-256`, and any
  other name replies 501 without changing anything. Byte ranges (`RANG`) are
  not implemented.
- `XSHA256` is the common non-standard form: `250 <64 lowercase hex digits>`.

Directories reply `550 Not a file`; missing paths, locked files and storage
errors use the ordinary filesystem replies. The file stays open for reading
until the digest is complete, so writers are refused meanwhile and the result
describes one consistent version.

The server reads the file in the same 1 KiB storage requests as a download and
starts each one a tick after the previous completed. Other sessions and the
log writer get the next turn at the single SD slot after every read, so a
transfer waits for at most one such read and a digest otherwise uses storage
time they leave idle. Busy transfers can slow a digest considerably, and a
multi-gigabyte file can take many minutes even on an idle server; no
intermediate `213-` lines are sent, so set the client's control timeout
accordingly. The session's idle timer does not run while a
digest progresses. Other commands on that connection reply 450 until it
finishes; ABOR cancels it (`426` then `226`), QUIT waits for the reply, and a
lost control connection closes the file. Use another connection for
transfers meanwhile. A digest is not shown on the Transfers tab and does not
make Power off ask for confirmation.

## File management and locking

`MKD` (`XMKD`) creates one directory; `DELE` removes a file; `RMD` (`XRMD`) removes
an empty directory. Every mutation requires login, configured writes and local UI
unlock. All commands share the canonical path checks and refuse the virtual root.
There is no server-side recursive deletion. A client can explicitly traverse and
remove a directory tree within the configured export.

`RNFR` selects a source and replies 350; the immediately following `RNTO` moves or
renames it and replies 250. Sources are session-local; any intervening command
consumes the selection. Existing destination objects are refused. Files and
directories can move between directories within the export, but moving a directory
into itself or its descendants is rejected using resolved FAT cluster identities.
A moved/deleted working-directory path in another session may become stale; that
client can return to `/`. Renaming never silently changes another client's CWD.

FatFs `FF_FS_LOCK=100` allows shared readers but refuses conflicting writers,
delete, rename or replacement of open objects, including case and short-name
aliases. The ARM9 wrapper additionally protects ancestors of every open file or
directory by resolving physical directory clusters. This covers the active file
log too. The lock budget covers 65 files, 32 directories and internal lookups;
two files per session cover the source and staging file during resume. Failed closes keep their slots reserved
rather than reusing a possibly locked object. Busy replies are 450, ordinary
missing/denied paths 550, unexpected storage failures 451.

Metadata operations are serialized under the existing filesystem owner. Once a
mutation or upload commit is dispatched, ABOR reports that commit is in progress;
control loss and shutdown still drain it. Lost replies can leave an operation
completed, so clients must inspect the destination before retrying.

Filesystem-written, synchronized, TCP-queued and TCP-ACKed bytes are separate
counters. Download 226 follows successful close and TCP acknowledgment. Upload
226 follows filesystem completion and publication. Receive credit is withheld
until storage accepts data; short writes and sync/close errors fail the transfer.
Individual files have the FAT UINT32_MAX limit, not a whole-file RAM allocation.
A storage adapter without download seek support rejects nonzero REST/RETR with
504 before opening the file; an implemented but busy seek callback is retried.
The native SD adapter supports seek. Upload completion counters describe successful
storage completion, not receipt of the final control reply by the client; losing
that reply never rolls back an already published destination.

ABOR, reset, control loss, link loss and local stop drain owned storage before
cleanup. A clean data FIN is an ordinary EOF; FTP cannot infer whether a sender
intended more bytes. FAT rename is not a guarantee of power-loss atomicity.
Never remove mounted media or deliberately interrupt writes.

## Core dispatch and completion boundaries

The raw lwIP server borrows configuration through shutdown draining. After
`ftp_server_drained()` succeeds, it retains only the final counter snapshot for
diagnostics; the caller may release or replace configuration. Failed starts
retain no new configuration reference.

The private handlers in `source/ftp/ftp.c` share the same session owner and
application-thread execution. `dispatch_command` consumes REST/RNFR tokens and
normalizes the command first, handles QUIT/NOOP/ABOR before the busy gate, then
runs public commands and the login gate before authenticated command handlers.
Path confinement, write unlock and passive-listener requirements remain in the
handlers that schedule work; storage is submitted later by `ftp_tick`.

`complete_storage_job` retires an accepted job once and accounts handle/byte
ownership before examining the current state. Cancellation may already have
changed that state, but cannot discard a completed OPEN or WRITE. Expected
missing-file and temporary-name collisions remain bounded upload retries;
other failures go through common error/cleanup handling. Successful completions
then route to upload, metadata or download/listing handlers. These handlers
borrow the shared result buffer only for that call. They do not poll recursively,
allocate new owners or move TCP acknowledgement and final-reply decisions out of
`ftp_tick`. Direct/staged sync, close and publication still precede success.

The tick coordinator accounts storage wait time and retires the pending result
before flushing replies and evaluating deadlines. It then gates on pending
storage, drains cancellation resources, orders QUIT/session closure, and only
then calls one upload, metadata or download scheduling handler. A handler that
recognizes a state stops dispatch even when blocked or after changing state;
there is no same-tick fall-through into another handler. Cleanup preserves
source/file/directory/temporary draining order. Download completion still waits
for all queued bytes to be acknowledged and for data close to succeed.

Named constants retain the existing login/collision limits and idle, passive,
transfer-progress and upload-checkpoint intervals. Host tests cover dispatch
ordering, token consumption, short I/O, failure replies and cancellation while
storage remains accepted. Debug and release cold-launch smokes on New 3DS XL
also passed binary/ASCII integrity, direct upload resume, Unicode filenames,
metadata/listings and file management, with clean logged teardown. Staged mode,
cancellation and injected storage failures were not retested on hardware for
this refactor.
The tick-handler and filesystem-owner extractions passed the same scoped
debug/release hardware checks, in addition to host tests and build validation.

## Implementation references

[source/ftp](../source/ftp/), [lwIP adapter](../source/ftp/ftp_lwip.c), and
[native storage](../source/arm11/ftp_storage.c) contain current behavior.
The [architecture](ARCHITECTURE.md) describes execution and cache ownership.
[Testing](TESTING.md) describes reusable validation procedures.

## Filesystem error diagnostics

A negative reply caused by a filesystem operation includes a short description
and numeric `operation` and `result` fields after the standard FTP reply code.
For example, deleting a missing file can return
`550 Filesystem failure: File or folder not found (operation 14, result -2)`.
When several backend errors map to one code, the message suggests a check
without assuming a specific cause. The first failure is kept
through cleanup, then cleared before the next operation. Result values belong to
the storage backend (native libn3ds/FatFs versus the host adapter); they are not
FTP status codes. Replies do not include private filesystem paths or credentials.
The compatibility client records these numeric fields without copying arbitrary
server reply text, so a failure remains diagnosable when SD logging also fails.

## Compatibility choices: Bernstein FTP guidance

[Bernstein's FTP guidance](https://cr.yp.to/ftp.html) informs interoperability
choices alongside the supported RFC subset. It is practical advice, not an
additional conformance standard.

The implementation supports Telnet-aware ABOR parsing,
TYPE L 8/case-insensitive parameter keywords, directory aliases, ALLO 202,
LF-only endings, orderly QUIT and 425 for a passive connection that never opens.
Details and limitations are above. Host checks cover fragmented framing and
backpressure, real lwIP urgent-marked payload, cancellation followed by another
transfer on the same control session, staged/direct upload sync failures and
QUIT reply ordering.
[Framing](https://cr.yp.to/ftp/request.html),
[transfer types](https://cr.yp.to/ftp/type.html),
[directory aliases](https://cr.yp.to/ftp/cwd.html),
[ALLO](https://cr.yp.to/ftp/stor.html),
[ABOR/QUIT](https://cr.yp.to/ftp/pipelining.html),
[transfer replies](https://cr.yp.to/ftp/retr.html).

LIST/NLST support single-file listings, synthetic access modes and
recent-time/old-year dates while preserving directory contents, MLSD/MLST and
literal paths. Unexpected STAT/OPEN/DIROPEN failures
return 451, consistent with later read errors; missing/denied targets remain 550,
busy handles 450 and restart-range errors 554. Numeric operation/result details
survive cleanup. Native write-protected media errors map to denied access.
Host error injection tests this distinction without damaging console media.
[LIST](https://cr.yp.to/ftp/list.html),
[Unix format](https://cr.yp.to/ftp/list/binls.html).

General ordered pipelining remains deferred under the
[parallel-session decision](#decision-parallel-sessions-no-general-command-pipelining).

Retain passive peer-IP checks, listener cleanup, TCP_NODELAY, conventional SYST,
one-shot REST and synchronized uploads. Same-IP checks do not authenticate clients
sharing a host/NAT; retain the trusted-LAN limitation.
[Security discussion](https://cr.yp.to/ftp/security.html).

Do not hide names containing spaces/hyphens, replace MLSD with EPLF, fake POSIX
CHMOD success on FAT or adopt unconventional PASV IPv6 encoding. Keep EPSV for
future IPv6. Retain ABOR because the client actually uses it, despite the author's
preference to omit it. Configure `max_sessions` to accommodate the client's transfer concurrency.
The template defaults to four; Transmit has been checked with five concurrent
sessions. Larger configurations remain hardware-unverified.
