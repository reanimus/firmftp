# Logging

The top screen always shows filtered chronological history. SELECT switches D-pad
focus between log scrolling and the bottom-screen dashboard. Optional SD logging is
independent of FTP write authorization. Server-tab Power off drains storage and shuts down. The Server tab
provides a Diagnostics action. See the [message audit](LOG-MESSAGE-AUDIT.md) for
individual templates and [configuration](CONFIGURATION.md) for validation rules.

```ini
log_level=info
log_display_level=info
log_file_level=debug
log_file=1
log_scrollback_bytes=196608
log_file_max_bytes=1048576
log_keep_files=8
```

Logs under Settings can change the file enable flag, threshold, size per
file and retained-file count. The threshold previews immediately. Save starts a
new file when enabled, without replaying messages from the disabled interval.
Disabling stops accepting new entries and lets the queue drain, sync and close.
A change to rotation limits keeps queued entries, finishes the current file
and starts the normal ownership checks under the new limits. Lower retention
can remove older recognized files during that rotation. Screen logging stays available throughout.

## Levels and diagnostics

Records use `[000012.345][I] component: message`, with elapsed monotonic seconds
and E/W/I/D severity. That is the form in log files. On screen the level letter
is left out, `[000012.345] component: message`, and the row is colored by its
level instead; see [log colors](INTERFACE.md#ownership-and-port) and the
`log_theme` setting. ERROR covers failures; WARN covers unexpected/recoverable
conditions; INFO covers user-facing network, service, client and file activity;
DEBUG covers internal protocol states and detailed counters. The same filter
is used for both outputs unless overridden: `log_level` defaults to INFO and
supplies the fallback for each output. `log_display_level` and `log_file_level`
override their respective output regardless of INI line order. Each accepts
`error`, `warn`, `info` or `debug`; duplicate keys and invalid levels are rejected.
The example above keeps INFO on screen and DEBUG in the file. File logging still
requires `log_file=1`; a DEBUG file threshold alone does not enable writes.
The shipped template retains INFO for both and disables file logging.
There are no periodic diagnostic dumps.

File-only events never enter screen scrollback, evict visible messages or trigger
redraws. Formatting is skipped when neither active output accepts the event.
File DEBUG still costs formatting and SD I/O; the existing bounded FIFO and storage
backpressure apply. The header shows both thresholds and file state. Before INI
is read, the small boot history uses INFO; retained boot entries are replayed to
the file using its threshold before the display filter is applied. Earlier DEBUG
events that were never retained cannot be recovered retroactively.

The Diagnostics action deliberately includes full DEBUG detail on screen and in
an enabled file even at quiet levels, without changing either filter afterward. It requires
a new activation and observes a five-second cooldown. Exit diagnostics respect each output's
filter: ERROR/WARN add no summary, INFO adds transfer totals, DEBUG adds
hardware/network/storage counters. For example, an INFO display gets exit totals
while a DEBUG file also gets detailed counters. A disabled or failed file sink
does not cause otherwise filtered detail to be generated. Snapshots append best effort;
if the file queue fills, their optional tail is dropped with a marker when possible.
Ordinary logs retain backpressure. No separate A-button save file exists.

Debug builds additionally retain a bounded [radio metadata recorder](RADIO.md#diagnostic-transport-recorder).
Its `radio trace` DEBUG records precede other details on a recorded terminal
radio failure, manual snapshot or exit. Automatic failure/exit output respects
the display and file filters; manual diagnostics retain the explicit override described above.
Release compiles this recorder and its buffer out with `FIRMFTP_RADIO_TRACE=0`;
existing error reporting and other diagnostic counters remain available.

Addresses and validated FTP paths are logged; credentials, PASS arguments and file
contents are not. Sanitize addresses/private filenames before sharing. Exception
stack dumps are separate and can contain credentials or data, as accepted by the
operator; exception handling does not recursively write through a failing SD path.

## Screen history

`log_scrollback_bytes` allocates a byte ring once from FCRAM, including 8-byte
metadata per newline-delimited entry. Range: 1650–8388608 bytes. The minimum holds
22 full-width rows of 66 characters plus newline and metadata, exceeding the
LVGL viewer's 19-row page; the existing minimum is retained for compatibility. Whole oldest entries
are evicted until a new entry fits. An entry larger than the ring occupies it alone
and ends with `[display truncated]`; the next entry evicts it. File output remains
independent and receives the full formatted text, subject to file errors/retention.

Internal ring reservations reject sizes smaller than a record header or larger
than the ring before evicting anything. The streaming writer reserves a header
then grows within capacity; resize caps each retained entry to its destination.
Host tests check invalid reservations leave history unchanged, wrapped headers,
and exact-capacity reservations alongside the public scrolling/file tests.

Up/Down move one rendered row, including inside wrapped entries. Holding repeats
after 400 ms, then every 75 ms. Left pages backward; Right returns live. New records
preserve the scrolled view until its contents are evicted. Normal refresh is at
most 4 Hz. LVGL receives separately positioned, clipped 66-column rows, so a full
row never introduces another wrap. Scrollback retains newline delimiters.
The donor console patch still handles LF/CR at an exact-width boundary for
exception output.
The matching header shows display/file thresholds, file status and Live/History;
its control hint follows SELECT focus. File status can refresh without a new log
entry. The log renderer neither polls storage nor owns another scrollback ring.

## Rotating files

When `log_file=1`, current builds use these paths across boots and build versions:

```text
sd:/3ds/firmftp/events.log       newest / active
sd:/3ds/firmftp/events.1.log     previous
sd:/3ds/firmftp/events.2.log     older
...
```

`log_keep_files` counts the active file, with 1–32 accepted and eight by default.
`log_file_max_bytes` includes the header, with 4096–16777216 accepted and 1 MiB by
default. Every boot starts a new file; reaching the size limit rotates when more
bytes arrive. Slot numbers reflect age, with 0 represented by `events.log`.
Each file starts with `# firmftp log v1` and a build identity line; these are file
metadata, not console events. Rotation itself does not add repetitive INFO logs.

Before rotation, the logger probes all 32 exact reserved paths and validates the
magic header of every existing file. It then removes expired slots, renames older
files from highest slot downward, and exclusively creates the active file. No
wildcards, recursive deletion, directory scans or arbitrary paths are used.
Unrecognized/empty/truncated files are preserved and stop file logging with an
ERROR on screen. Read/check/remove/rename/create errors also stop only file logging.
A rename collision never overwrites the destination. No filesystem failure is
reported as a successful save.

The active file is synchronized and closed before rotation. Headers are synchronized
before log bytes. A record can span files to maintain a hard per-file size limit;
read retained files oldest-to-newest, ignoring the two metadata lines. All bytes are
written in order, but retention deliberately discards old files. An entry larger
than the total retention budget will eventually lose its oldest segments, even
though formatting and file output do not truncate it at the screen-buffer limit.

Reducing retention removes expired recognized slots at the next boot/rotation.
Reducing maximum file size applies to new files; previously larger files remain
until aged out. Legacy `events-<build>-<NNN>.log` files are preserved and are outside
this new retention budget. Archive/remove those manually after collecting evidence.

FAT directory updates are not a power-loss transaction. A crash during rename may
leave gaps; the next rotation accepts them. A crash during header creation can leave
an empty/partial file: preserve it for inspection, then move it out of the reserved
namespace to restore logging. Do not deliberately cut power to test this.

## Flush, synchronization and ownership

A separate fixed-size FIFO feeds 1024-byte writes: 64 KiB in release, 3 MiB in
diagnostic builds to accommodate the expanded radio recorder's text output.
Native logger state is allocated from the FCRAM heap for the application lifetime;
only the separate aligned IPC batch is shared with ARM9. File bytes do not depend
on screen eviction. A complete 8,192-record radio snapshot fits in an otherwise
empty debug FIFO with headroom for ordinary diagnostics. Existing queued data or
repeated snapshots can still cause best-effort truncation; shutdown deadlines
and rotation limits are unchanged. Small batches become eligible within two seconds, and dirty files
sync every five seconds when storage is available. ERROR records bypass both timers:
all queued bytes through that error are written and synchronized at the next safe
filesystem opportunity, including when they cross a rotation boundary.

One ARM9/PXI filesystem owner serializes FTP and logger jobs. Probe open/read/close
steps retain ownership until complete. After a successful open, even a failed read
or invalid header must finish close before returning the probe result. A close
error takes precedence over the read/header result and prevents rotation.
The native adapter uses the shared IPC word helpers; cache-line buffers and the
single outstanding command remain owned until completion. Rotation deletion has a ten-minute response
budget; other logger operations retain five seconds. See
[storage timeouts](STORAGE-TIMEOUTS.md). An ownership/timeout failure is terminal
because reusing buffers
would be unsafe. Ordinary file errors disable the sink while screen/network service
continues. Short writes, sync and close results are checked. Safe poweroff permits up to
30 seconds to drain, excluding the separately bounded rotation-deletion wait,
then bounded cleanup before unmount. A full FIFO that cannot drain within five
seconds disables file logging visibly while retaining any in-flight owner; it
does not panic over a valid long FTP operation. `log_file=0` performs no
file probes, cleanup, rotation or writes.

On a forced POWER hold, firmftp skips exit diagnostics. After FTP cleanup,
the final flush queues one `[W] shutdown: Emergency shutdown (POWER held)`
line if the file accepts warnings. A full queue drains enough data first.
Seeing the line confirms that emergency cleanup reached the log flush.
Power can still fail before sync, close or unmount completes.

The tests exercise the production state machine, real native PXI binding, stream
splits, retention/restarts, reduced counts, unknown files, busy storage, short writes
and injected filesystem errors. Hardware coverage is summarized in
[support guidance](RELEASE.md).

## Text encoding

File output preserves UTF-8 text, including filenames and characters split across
formatter or write batches. ASCII control bytes other than LF become `?`.
Scrollback keeps the original bytes for replay; rendering substitutes `?` per
non-ASCII byte for the existing bitmap font. A display record stores its level
in its header rather than as text, so entries logged before the file opens are
replayed to it with the `[I]`-style tag put back after the timestamp. Row counting and single-row scrolling
use those rendered byte positions. Display truncation cuts are padded at UTF-8
boundaries so replay does not end with a partial character. The attached file
writer receives full entries independently of display truncation.

Save resizes screen history, keeping the newest entries that fit and returning to live view.

## Runtime measurements

In a debug build choose **Server → Diagnostics**. The existing detailed
snapshot includes these measurements under **runtime**. Automatic exit snapshots
respect the usual DEBUG level filter. There are no periodic measurement messages.

- Stack usage estimates the deepest touched byte of the 64 KiB ARM11 application
  stack since early startup. It includes a small initialization margin. Unwritten
  stack space and other cores' stacks are outside this estimate.
- Guarded heap bytes show live requests, peak concurrent requests and the
  largest single request. Newlib reports its arena, allocated and free bytes,
  free block count and interior free bytes excluding the top chunk. The last two
  are fragmentation indicators. They do not measure the largest contiguous allocation.
- Timings give sample counts and mean and maximum microseconds since boot.
  The pump gap includes waits between application polls. LVGL timing includes
  input, timers, drawing and flushing in the timer handler. SD timings cover
  asynchronous ARM9 reads, writes, syncs and other storage requests from
  submission to observed completion, including scheduling delay. NAND loading
  is excluded. Categories without samples are omitted.
- TX slots, lwIP packet buffers, TCP segments and network heap bytes show
  current usage, high-water marks and configured capacities from the network
  owner. Network counters can restart with that owner.
