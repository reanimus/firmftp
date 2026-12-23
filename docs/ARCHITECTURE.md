# Architecture

One ARM11 application core owns radio transport, upstream wpa_supplicant integration,
lwIP raw callbacks, FTP sessions and UI. ARM9 owns SD/FatFs. Native startup comes from
the pinned open_agb_firm/libn3ds foundation; no Nintendo OS services, compatibility
mode, Linux runtime or additional scheduler is used. Core 1 stays in donor standby;
cores 2/3 are not enabled. Interrupt handlers capture bounded work; protocol and
filesystem work runs in application context.

FTP concurrency uses independent sessions, each with one outstanding operation;
general ordered command pipelining is not advertised. Preserve responsive ABOR
and orderly deferred QUIT. See the [protocol decision and client evidence](FTP.md#decision-parallel-sessions-no-general-command-pipelining).

## Application attempt lifecycle

`source/arm11/app_lifecycle.c` manages an application-owned `AppLifecycle`:
current attempt timing/readiness, the bounded completed-attempt ring, lifetime
FTP totals and existing recovery backoff. The instance lives in the boot-cleared
FCRAM workspace and survives reconnects. This consolidates the prior history
array and small bookkeeping globals; it does not move any IPC/DMA buffer or
change ownership of radio, security, FTP or storage objects.

The module has no native callbacks, waits or logging. Main supplies monotonic
times and borrowed owner results, marks first service readiness, records each
ended attempt once, and checks local cancellation before requesting the next
recovery decision. The existing `recovery_next` policy still chooses stop,
rescan or full restart. Main performs timed waits and configuration reloads;
the radio orchestrator performs operations within the live SDIO session.
Failed joins never accumulate the previous service's FTP
counters, and history eviction never trims lifetime totals.

Inner radio callbacks can record several rescans before the outer SDIO session
returns. Main records an outer failure only if no inner attempt was recorded;
once SDIO returns, `app_lifecycle_quiesced` updates the latest record's radio
result and can only revoke its clean status. It neither records another attempt
nor adds transfer totals again. The outer error/quiesce gates still run before
any full restart. First-ready timestamps survive subsequent key-update events;
readiness resets backoff without resetting lifetime retry counts.

The standalone host test exercises the actual module, including long histories,
32-bit counter crossings, ownership gates, backoff and outer cleanup. The native
harness separately tests its real main-loop capture/readiness integration.

## Application network configuration

`source/arm11/app_network.c` groups private INI settings, active Wi-Fi settings,
saved system profiles, per-attempt credential material and the directed scan
plan in one `AppNetwork`. Main owns the instance in the boot-cleared FCRAM
workspace. The module prepares credentials and scan plans; it does not own the
radio/session/authenticator or move any cache-aligned IPC buffer.

Saved profiles and their failure order survive rescans and clean radio restarts.
An explicit INI SSID bypasses NAND and erases the saved cache; otherwise a
successful load is reused until terminal exit or explicit override. Each scan
resets selection and bounded per-profile scan counters/peak RSSI. The same
production eligibility parser feeds those non-secret diagnostics; one DEBUG
summary is emitted after each scan before credentials/failure history change.
Selecting a saved profile copies its paired Wi-Fi/IP
configuration before obtaining fresh entropy. Scan plans borrow persistent
profiles; credential material owns its copied keys. The radio orchestrator
erases that material after authentication and TCP/IP seeding, whether initialization succeeds or
fails. Cache erasure intentionally preserves independent diagnostic results.

Synchronous UI/cancellation hooks are borrowed only for the preparation call.
The native file logger is paused before NAND loading. Main still drains/checks
FTP and log storage ownership before reading the INI; its aligned configuration
IPC buffers, short-read/close checks, input erasure and root validation stay in
place. The host native harness exercises the extracted module through these
actual handoffs, including load errors, explicit bypass, cancellation, all six
scan entries, key ownership and terminal cache erasure.

## Radio/session orchestration

`source/arm11/app_radio.c` owns the synchronous control flow inside a live SDIO
session: bootstrap/scan, transition to the service bus settings, authentication
and TCP/IP seeding, serving, attempt capture, recovery decisions and rescans.
`AppRadio` is a borrowed view of the existing application owners, not a copy or
new allocation. Large owners remain in the same FCRAM workspace; small flags and
pending restart/input results are grouped in `AppRadioState` for live UI access.
The module performs no display rendering or configuration-file IPC.

The native hooks supply UI/cancellation, monotonic time, attempt capture/draining,
cancellable waits and configuration reloads with the existing storage gates.
Same-firmware rescans restore only the verified bootstrap identity; AP selection
and authentication are fresh. A full-restart decision returns to main without
waiting or bootstrapping again. Main still requires successful SDIO quiesce,
checks cancellation, finalizes the attempt and only then waits/reloads/restarts.
Unsafe owner cleanup stops instead of entering either recovery path.

Transport/session callback adapters borrow a small call-local context. The
session clears its link on teardown, and the orchestrator clears the transport's
observer/context before returning so no pointer into its stack escapes. Terminal
cleanup erases transient material/settings and packet/identity bytes. Only the
requested restart path retains the saved-profile cache. Diagnostic counters and
the transport recorder survive for inspection.

Host orchestration tests script the radio/session boundaries while running the
actual loop and recovery policy. They cover callback routing, first-scan AP
absence, rescan identity, restart handoff, unsafe owners, cancellation/wait/reload
failures, bus/auth/seed failures, key erasure and diagnostic/release tracing
variants. The separate native handoff and protocol tests retain actual security
and network implementations; scripted orchestration does not simulate hardware.

## Application diagnostic boundary

`source/arm11/main.c` owns live state and the lifecycle instance. It assembles an `AppDiagnostics` view for `source/arm11/app_diagnostics.c`, which
formats platform, radio, connection, authentication, IP, FTP/history and TCP
sections. The view borrows result objects and oldest-first attempt pointers;
only small scalars and pointers are copied. Credentials and whole session or
transport objects are not copied onto the stack. All owners remain in their
existing memory regions.

Formatting runs synchronously on the application core. It does not pump protocol
work, mutate source counters or start/poll filesystem jobs. The existing EventLog
snapshot scope prevents recursive snapshots and makes file queuing best effort.
INFO totals include the live FTP counters only while serving; completed totals
remain independent of history eviction. Only an explicit manual request forces
sink levels. Firmware hash failure stops subsequent detail sections, emits the
existing warning and always ends the snapshot scope. Logging text and order are
preserved by the formatter extraction. Subsequent cleanup removes unused
negative-probe and stored-nonce-slot fields, and makes the service mode label
independent of security. The service-end screen labels AP compatibility and
authentication status generically; the connection log names the configured
security mode.

## Cryptographic ownership

Each CPU owns an independent TF-PSA-Crypto instance in application context.
[Cryptography](CRYPTO.md) describes entropy, initialization, bounded volatile keys
and authentication cleanup. No PSA handle or context crosses IPC.

## Memory and platform ownership

| Resource | Layout / owner |
| --- | --- |
| ARM9 image | AHB load/entry 0x08000040; end <=0x080F0000 |
| ARM9 stacks | System DTCM 0xFFF00000–0xFFF03C00; IRQ to 0xFFF04000; exception in ITCM mirror |
| ARM11 code / writable state | AXI load 0x1FF89000; entry 0x1FF89034; code/data/BSS end <=0x1FFFF000; last 4 KiB reserved for donor vectors/stacks |
| ARM11 stacks | Core 0 bootstrap 0x1FF80000–0x1FF82000; application 64 KiB at 0x27E01000–0x27E11000; core 1 remains 0x1FF82000–0x1FF84000 |
| MMU tables | Donor tables from 0x1FF84000, below image |
| ARM11 newlib heap | `.newlib_heap`, NOLOAD FCRAM 0x20200000–0x27C00000; 122 MiB shared by ordinary/aligned allocations, initialized before constructors |
| FCRAM image | `.fcram_text` at 0x27C00000 followed by page-aligned `.fcram_rodata`, bounded by 0x27E00000; UI/ThorVG/C++ and application helper code, TZif data, fonts and map assets |
| FTP/network workspace | `.ftp_work`, NOLOAD FCRAM 0x20000000–0x20200000 reserved; linker/ELF checked |
| Screen history / NAND extraction buffers | Standard malloc/aligned_alloc/free from the same newlib heap; screen history 1650 bytes–8 MiB, NAND IPC buffers aligned to 32 bytes |
| DSP RAM | UI/TLS/selected crypto code followed by page-aligned constants/unwind tables loaded at 0x1FF00000; 508 KiB usable plus final 4 KiB guard; UI code read-only/executable, constants read-only/non-executable |
| Exception output | ARM11 exception stack 0x18400000–0x18500000 in VRAM; donor fallback vectors |
| Display | GFX interrupts and VRAM framebuffers; LVGL dashboard and log viewer; top text uses the donor Linux 6x10 glyphs; see [interface ownership](INTERFACE.md) |
| ARM11 time | Independent private timer, /256 downcounter, accumulated monotonic uptime |
| ARM9 time | Timer 0 /1024 cascaded into timer 1; donor timer 3 reservation retained |
| Radio | ARM11 TMIO2 at 0x10122000, programmed I/O, four-bit SDIO at 4.19 MHz |
| Storage | Original ARM9 SD controller placement, programmed I/O; no storage/radio DMA rewrite |

Startup explicitly zeros/cleans the FTP workspace once. Reconnect must not clear
persistent allocator metadata, lwIP timer nodes or logging history. Application
configuration/authentication/session state, aligned configuration IPC buffers,
lwIP interface/TX buffers and the memory-test stream also use this arena to keep
AXI available for code and small native state. The IPC buffers retain their
complete 32-byte cache-line ownership within the existing FCRAM mapping.
Debug-only radio tracing adds a 256 KiB metadata ring and bounded summary inside
the existing transport object in this arena. The same ARM11 application owner
captures it; there are no IRQ/ARM9 accesses or new radio I/O. The native file
logger state is a process-lifetime newlib/FCRAM allocation, with a 3 MiB debug
FIFO (64 KiB in release). Its separate cache-aligned IPC batch remains in the
fixed workspace; the heap queue is never passed to ARM9 directly. Terminal transport
failures freeze it before cleanup. Release omits its code and storage through
`FIRMFTP_RADIO_TRACE=0`; see [recorder semantics](RADIO.md#diagnostic-transport-recorder).
The radio transport also retains production implicit best-effort stream state
across rescans, independently of trace storage. Valid target timeout events clear
it; full bootstrap resets it. Data submission ensures a stream exists and reserves
setup plus payload credits without recursively polling RX. See
[stream lifetime](RADIO.md#implicit-best-effort-stream-lifetime).

The FIRM has four load sections: ARM9 AHB, ARM11 AXI, ARM11 DSP TLS code/constants,
and UI/vector code plus immutable assets in reserved FCRAM.
`arm11/arm11.ld` retains page-aligned `.ui_text` (TLS/crypto), `.rodata` and optional ARM unwind tables in DSP, while
`.text`, `.data`, constructors and `.bss` remain in AXI. The build extracts two
separate ARM11 binaries and verifies each against its ELF load segments. DSP
pages containing constants become read-only/execute-never through the existing
MMU rodata mapping; the remaining DSP code has its own read-only/executable
mapping and unused DSP pages retain donor writable/execute-never mapping.
The last DSP page remains unmapped as the stack guard. The last AXI page is
excluded from the image, preserving donor fallback vectors and temporary
secondary-core stacks. Debug retains `-O2`, ARM mode, hard-float ABI, stack
protection, no-inline diagnostics and stack-usage output without per-module
`-Os` overrides. Release retains optimization/LTO.

Startup maps DSP banks before C code, clears AXI BSS, starts the independent
timer and selects the SoC mode before waking core 1 and installing MMU mappings.
Only then does core 0 set newlib's `fake_heap_start`/`fake_heap_end` to the linker
reservation and call `__libc_init_array`. Other cores wait with an independent
two-second deadline and memory barriers for constructor completion before their
system/kernel initialization. No malloc, allocator metadata or constructors may
run before this handoff. Chainloading supplies initialized physical FCRAM, as
already required by the fixed FTP workspace; this does not reset the DRAM
controller. The NOLOAD heap need not be zeroed: malloc returns uninitialized
memory, while calloc still clears its allocation.

The first 2 MiB remain reserved for `.ftp_work`; newlib owns 122 MiB,
from 0x20200000 to 0x27C00000. The next 2 MiB contain the loaded FCRAM image:
LVGL/ThorVG, UI, C++ runtime and application-only settings/timezone/log/diagnostic
helpers, then immutable assets. These functions are first called after MMU setup.
Linker selectors retain object identity across LTO. Separate ELF RX/R segments
form one contiguous fourth FIRM section; the verifier checks exact bytes and
page boundaries, disallows writable loaded FCRAM, and pairs it with the smaller
heap. Old constants-only bundles retain their separate validation path.

MMU setup demotes the enclosing 16 MiB supersection, then installs two coarse
page tables for the image. Code pages are read-only/executable, constant pages
read-only/execute-never; unused image tail pages are unmapped. Mapping completes
before L1 data cache enable and the constructor handoff. The next MiB remains reserved
for the application stack: only 0x27E01000–0x27E11000 is RW/XN; its first page and
tail remain fault guards. No heap or stack page becomes executable. Core 0
switches SP after MMU setup returns, with no live C frames to migrate. Other cores
retain their stacks. Panic output recognizes both stack ranges. The final MiB
of baseline FCRAM remains unused.

Ordinary malloc/calloc and aligned_alloc use this heap, including UI image caches,
screen history and NAND buffers. IPC allocations are rounded to complete cache
lines by their callers; configuration parsing retains its bounds.
Private NAND buffers use compiler-resistant clearing before standard free.
The allocator does not eagerly touch or clear all 122 MiB.

### New model startup and cache ownership

Before MCU identification is available, core 0 checks CFG11_SOCINFO for the
retail LGR2 capability set (7). Original 3DS, 3DS XL, 2DS and unknown capability
sets skip the New-only registers. New 3DS, New 3DS XL and New 2DS XL select
804 MHz. The switch uses WFI with the PDN completion interrupt and a two-second
private timer wakeup. A mode mismatch, timeout or stuck cache operation stops
startup. Cores 2 and 3 stay parked and DMA routing stays unchanged.

`source/arm11/new3ds.c` checks the PL310 identity and associativity before
enabling L2. With an inherited active controller, it cleans all ways, waits
for CACHE_SYNC and disables allocation. Both startup paths invalidate all
ways (0xFFFF on the 16-way part), wait for way completion and CACHE_SYNC,
then enable L2. Cold tags are never written back. An unavailable L2 is
logged as a warning. Code and read-only assets can use L2. Writable baseline
FCRAM, AXI data, stacks and VRAM use inner write-back with outer non-cacheable
attributes in New mode. Preserve L1 cache-line ownership and maintenance on
both CPUs. ARM11 drains controller writes after L1 clean/flush and DSB
before publishing a PXI buffer or the asynchronous FAT clock word. On
completion ARM11 synchronizes the controller before L1 invalidation to
discard speculative fills. These buffers have no L2 lines to maintain.
Keep them free of outer-cacheable aliases.

If a future change shares outer-cacheable memory with ARM9 or a device,
CACHE_SYNC alone is insufficient. Clean L1, execute DSB, clean the physical
range in PL310 and synchronize it before handing off. After the device
finishes, invalidate the physical range in PL310 and synchronize it before
invalidating L1. Use separate operations and exclusively owned cache lines.

**Runtime performance switch.** The initial boot runs at 804 MHz with L2.
After the configuration is loaded, and after ARM9 confirms a changed setting
was saved, the ARM11 application core applies `new3ds_boost`. Changing this
setting alone leaves FTP sessions and storage owners intact. Mode 1 selects
268 MHz and mode 5 selects 804 MHz. Both retain LGR2 and the same MMU
tables, GPU mode, PL310 register mapping and IPC limits.

Core 1 remains in the donor standby WFI loop. Core 0 masks IRQ dispatch,
cleans L1, drains L2, then cleans, disables and invalidates L2 before
downclocking. Going up, it raises the clock before invalidating and enabling
L2. The PDN interrupt and a private watchdog in one-shot timer mode can wake
WFI. The free-running timer used for FTP and network deadlines continues
uninterrupted. Restore the interrupt routing, priority and mask before
resuming application work. Do not wake core 1 or repurpose the watchdog
without revisiting this sequence.

Both LGR2 modes expose a private 128 MiB extension at `0x28000000–0x30000000`
(end exclusive). Only New mode maps it, as RW/XN. It is outside the allocator
and the ARM9 IPC range. The current workload offers little reason to allocate
it. Transfers stream through bounded buffers, scrollback tops out at 8 MiB
and the diagnostic log queue uses 3 MiB. Check runtime heap peaks and
fragmentation before adding allocator complexity.

If memory pressure warrants it, a custom allocator could check the active
mode at runtime and pool the existing newlib heap and extension behind one
allocation API. Treat them as disjoint regions. Extending `fake_heap_end`
across the intervening code, assets and guarded stack would corrupt them.
Track each allocation's region for free, realloc, alignment, guards and
usage reporting. Keep IPC and DMA allocations in the baseline range and
check their full extent at handoff. On original hardware use newlib alone.

[Hardware coverage](RELEASE.md#supported-configurations) includes the New 3DS XL
with boost enabled. To verify the runtime switch, cold-launch on a New and an
original console. Check the New-only debug message and compare elapsed time
to a wall clock.
Toggle boost both ways on the New model during byte-verified transfers with
logging active, confirm the client remains connected, and check that a
saved Off choice persists across a cold launch. Verify the switch is absent
on the original model. Exercise both screens and NAND loading. Check clean power-off and normal boot.

### Heap guards and IPC

The donor FCRAM allocator is excluded from the ARM11 source list, removing its
separate pool and bookkeeping. The graphics-specific VRAM allocator remains,
with its small metadata allocations coming from newlib. Linker assertions and
ELF checks reject overlapping, loaded or misplaced heap/workspace reservations.
Current native builds require the full unified heap; older two-section bundles
and the earlier three-section/1 MiB heap layout remain verifiable for rollback.

Debug builds wrap malloc, calloc, aligned_alloc, realloc and free in
`source/arm11/heap_guard.c`. They retain normal alignment, place red zones before
and after each user's buffer, and checksum private size/base metadata. Free and
realloc check the header and allocation bounds before reading the trailing guard
or releasing the original base. Arithmetic overflow/invalid alignment fail;
failed realloc leaves the old allocation owned by its caller. These are bounded
corruption diagnostics, not a substitute for memory safety or a security boundary.
The donor AXI-sized heap wrappers are disabled; stack guards and panic diagnostics
remain enabled. Release uses newlib directly without wrapper metadata/red zones.

DSP constants are ARM11-only: never pass a DSP pointer directly in an ARM9 IPC
buffer descriptor. The configuration filename is kept in writable AXI data;
other active filesystem paths and buffers use stack/FCRAM storage. Keep IPC
range validation restricted to the shared AXI/FCRAM ranges below. Additional
writable globals, scratch memory or executable code could use spare DSP RAM,
but would require explicit placement, initialization and MMU/ownership review.
DSP constant placement and the unified FCRAM newlib heap have scoped
HARDWARE_PASS coverage in debug and release on New 3DS XL: cold launch, NAND
firmware loading, byte-verified FTP download, display/scrolling, START shutdown
and normal boot afterward. Debug coverage also includes aligned allocation
guards and manual diagnostic snapshots; release uses newlib directly. Original-model
hardware coverage of this layout/allocator remains pending. These smoke checks
do not establish whole-heap or cache/pressure behavior or resolve the separate
radio-recovery issue.

The patched donor retains MMU and interrupt setup. PXI passes aligned
ARM11-visible RAM buffers with existing clean/flush/invalidate handling. ARM9
outputs own complete 32-byte cache lines, including the scalar configuration
and firmware file handles/counts; start alignment alone is insufficient. `volatile` is not used
as a substitute for inter-CPU coherency.

`include/ipc_arguments.h` describes the existing 32-bit PXI word format: send
buffer descriptors, receive descriptors, then scalar parameters. Each descriptor
is an address and byte count. Counts and scalar offsets derive from the existing
command encoding in libn3ds's `ipc_handler.h`; no command IDs or wire layouts are
changed. The helpers do not allocate, touch caches or validate pointers. FTP
storage, logging, private NAND, synchronous filesystem, clock registration and
entropy request construction use them. Argument words are copied by PXI at submission, while referenced
buffers retain their existing lifetime and cache-line ownership.

`source/arm9/ipc_dispatch.c` owns dispatch behind a small donor `IPC_handleCmd`
forwarder. PXI still queues work for ARM9 application context and publishes the
reply. The dispatcher validates structure, invalidates send buffers, validates
path contents, executes one operation, then flushes receive buffers even if the
operation returns an error. Host checks use the actual forwarder/dispatcher and
literal wire vectors to exercise parameter ordering and failed-operation cache
handoff. They do not establish physical cache coherence.

`source/arm11/filesystem_ipc.c` implements the existing synchronous `fs.h` API
used for configuration and root validation. Callers still pause/drain asynchronous
storage before entering it and supply buffers with the existing cache-line
ownership. Descriptor lengths are unchanged, including four-byte scalar outputs;
their enclosing allocations must still own full cache lines. Clock registration
passes a persistent address as a scalar, while entropy commands receive a full
cache line and erase/clean it after both success and failure.

`source/arm9/filesystem.c` implements the other side of `fs.h`: bounded handle
tables, exact-object FatFs locks, ancestor checks, typed removal, metadata updates
and replacement/rollback. The donor filesystem translation units are empty;
there is one implementation per CPU. FatFs itself, its configuration and disk I/O
remain in the pinned/patched library. This extraction retains the donor API and
notices, application context, close-failure lock retention and serialized mutation
rules. The existing fake-backend and real-FatFs RAM-disk tests compile the owned
implementation directly.

#### SD clean shutdown

ARM9 checks two independent indicators when mounting the SD card.

- Bit 0 of the volume boot sector's state byte is set on a dirty volume
  (byte 37 on FAT12/16, byte 65 on FAT32). This follows the
  [Linux FAT driver](https://github.com/torvalds/linux/blob/master/fs/fat/inode.c).
  ARM9 reads the cached boot sector before loading FSInfo and never rewrites
  the state byte.
- The FAT[1] clean shutdown bit is clear on a dirty volume (FAT16 bit 15,
  FAT32 bit 27). ARM9 checks every FAT copy.

Either indication triggers one startup warning and invalidates cached
free-space hints. The incremental count can rebuild those hints. The private
NAND volume skips both checks.

On FAT16/32 the first SD write clears the clean bit in each FAT and requests
`CTRL_SYNC` before writing file data or metadata. A separate sector buffer keeps pending edits
out of this first write. Read-only sessions, including free-space scans,
do not change the marker. Explicit unmount requires closed handles and a
successful filesystem sync. If every FAT copy was initially clean and no I/O
failure was recorded, ARM9 restores the clean bits, mirror first and primary
last. A dirty boot sector alone therefore leaves no new dirty FAT marker.

Failure during restoration returns an error and attempts to mark both dirty
again. The SD driver uses synchronous writes. Its `CTRL_SYNC` adds no further
hardware flush. A forced power cut can interrupt any sector write, so this
marker cannot guarantee consistency or replace safe shutdown.

#### SD removal

ARM9 arms removal detection when the SD slot first reports a card during
initialization. The TMIO interrupt latches removal before acknowledging the
edge. A foreground presence check also catches a missing card. ARM9 publishes
the event in the outgoing PXI SYNC byte independently of the command FIFO.
The latch lasts until power off, even if a different card appears immediately.
SD command waits abort, the free-space scanner stops and new SD operations
fail. Neither the private NAND controller nor Wi-Fi SDIO signals this event.

ARM11 samples the latch during normal polling and shutdown. The session owner
cancels transfers, closes sockets and quiesces the radio. Outstanding IPC
buffers remain owned until their replies arrive. File logging stops without
flushing and ARM11 skips clean unmount. After teardown, the warning replaces
ordinary controls and only power off remains available.

#### IPC validation

ARM9 validates the complete IPC command code (including descriptor/scalar counts)
before cache maintenance. Descriptor ranges must stay within ARM11 AXI RAM
`0x1ff80000–0x20000000` or baseline FCRAM `0x20000000–0x28000000`, with no endpoint
overflow. Typed outputs require their size/alignment; directory counts must fit
the declared FILINFO buffer. Paths are capped at 2048 bytes and checked for a
terminator after send-buffer invalidation, before filesystem dispatch. Invalid
requests return `RES_INVALID_ARG`. This contains accidental corruption; it is
not isolation against malicious ARM11 code. The private NWM loader retains its
stricter FCRAM/alignment/operation checks. ARM11 still owns cache-line allocation
and buffer lifetime until completion. Whole-file chain operations have a ten-minute response budget; other requests
retain five seconds. Low-level hardware waits are unchanged. See
[storage response budgets](STORAGE-TIMEOUTS.md).

## Layer interfaces

- Platform/runtime: display, input, monotonic time, panic, shared storage IPC.
- SDIO/bootstrap: independently timed enumeration, known chip/profile selection,
  validated RAM firmware upload, calibration through the reviewed native path.
- HTC/WMI: bounded endpoint/credit queues, management events, Ethernet conversion.
  Malformed BSS observations are discarded before scan observers/network selection,
  with a saturating per-scan counter in DEBUG diagnostics. Other observations in
  the scan remain usable. Invalid HTC/WMI headers, event state, reported scan
  frequencies and channel-list responses remain protocol errors; rejected beacons
  never expand allowed channels.
- Security: pinned upstream supplicant state machine; bounded native OS/driver,
  crypto and RNG adapters. Explicit WPA/WPA2 cipher policies and static WEP keys;
  no silent security downgrade. Saved type-0 Open profiles explicitly authorize
  unencrypted association without a supplicant/key transaction. Explicit legacy
  modes and saved WPA2/WPA1-AES/WEP-128/Open combinations have scoped hardware
  coverage; the tested variants and remaining limits are in
  [release evidence](RELEASE.md#supported-configurations).
- IP: lwIP 2.2.2-dev (pinned snapshot), NO_SYS=1 raw API, IPv4 DHCP or static settings, ARP/ACD/ICMP/TCP,
  IGMP and the upstream mDNS/DNS-SD responder. No sockets/netconn. FTP listener
  ownership controls discovery; stopping or changing address removes the
  registration and its pending timers/packets. One global UDP PCB remains
  reserved after first use. See [network discovery](NETWORK.md#local-network-discovery).
- FTP/storage: per-session state and copied commands; asynchronous ARM9 operations.
- Logging: bounded event metadata, application-context formatting, independent
  display/file thresholds, screen ring, file FIFO and asynchronous rotation.
  File-only records bypass screen storage and redraw accounting; shared
  formatting runs only when an active output accepts the event.

Networking callbacks copy/queue bounded metadata. FTP event consumers process at
most eight events per pump; 64 queued events fit without allocation growth. Hardware
waits and operations retain deadlines even though service/reconnection are unlimited.
Fatal IPC timeout preserves stage/stack diagnostics rather than speculatively reusing
owned buffers. Panic requests ARM9 cleanup and retains local power-off controls.
Stack dumps may contain sensitive material; normal logs exclude credentials.

## Application lifecycle checks

The Power off UI action routes through the unsaved-settings confirmation.
START has no service action. An accepted shutdown suppresses write unlocks
and diagnostics throughout draining. L/R switch tabs and diagnostics is a UI action. Reconnect refuses configuration reload
before opening the INI or mutating settings if FTP storage or the file logger
still owns work; normal recovery drains both first. A latched cancellation skips
the reload. Recent attempt records form a bounded history, while boot transfer
totals include each served attempt independently of record eviction. Failed
scans/joins do not recount the previous service's counters.

`test_app_lifecycle.c` includes the actual native application handoffs, using
hardware/storage shims with real configuration, scan selection, credential,
supplicant and network-seeding code. It checks the above ordering and follows
saved WPA2/WEP/Open profiles through selection, copied material, auth initialization
and erasure, including cancellation and explicit-INI replacement. These are host
ownership checks; native storage IPC and physical radio behavior have separate
coverage.

## Credential lifetime

ARM11 prepares private `WifiAuthMaterial` before wiping parsed INI secrets.
This buffer owns the PMK, device nonce and (for WEP) selected static key until
scanning finishes and authentication starts. Both startup and reconnect use
this handoff; saved-profile selection copies into the same material after its
scan. Authentication copies WEP bytes into a bounded pending action. After
TCP/IP seeding, the caller erases material; submission/teardown erases the action.
Failure/cancellation cleanup also clears material. Never read credential bytes
from `settings` after `firmftp_config_clear_key()`. Saved profiles remain in a
separate bounded private cache for rescans and are cleared on explicit override
or terminal cleanup. No key bytes or key fingerprints enter logs.

lwIP's noncryptographic xorshift seed is the first four little-endian bytes of
`HMAC-SHA1(device_entropy, "firmftp lwip rand v1")` (zero maps to one).
The temporary digest is erased. DHCP transaction IDs and ACD timing therefore
do not expose raw supplicant DRBG seed bytes. TCP ISNs retain their separately
derived per-attempt secret and connection-tuple HMAC; xorshift is never used for
security-sensitive randomness.

## IPv4 configuration

`FirmftpConfig.ip` owns four-octet address/mask/gateway values; a zero-initialized
`NetIpConfig` selects DHCP. The Wi-Fi session copies these settings on every
attempt, after configuration reload. `net_ip_start` validates and copies them.
The single ARM11 lwIP interface remains unaddressed until DHCP or static ACD
completes. Manual mode attaches a separate fixed `struct acd`, without allocating
a DHCP client PCB. Its application-context callback installs the address/mask/
gateway on `ACD_IP_OK`, or clears the address and invalidates FTP on `ACD_DECLINE`.
The session owner drains storage, stops/removes ACD and retries via existing
recovery; it never chooses a replacement address or switches modes automatically.

Static checking retains a 25-second attempt deadline, cancellation and the normal
unlimited reconnection policy. lwIP supplies ARP probing/announcements and ongoing
address defense. IP readiness and PASV use the same current interface in either
mode. Historical diagnostic fields `lease`/`lease_obtained` (and `dhcp_lease` in
snapshots) mean the last usable address in either mode; `static_ip` distinguishes
manual assignment and `ip_conflict` records a conflict. DHCP state stays off in
manual mode. Stop clears the interface, queued frames, ARP state and listeners.

## Storage and protocol completion

One PXI request is outstanding at a time. ARM9's ISR captures the command; its main
loop executes it with IRQs enabled. ARM11 retains buffers until completion. FTP
copies bounded paths/chunks into aligned per-session storage and rotates scheduling
among sessions. In-flight filesystem operations drain before cancellation closes
handles. There are 65 file handles (two per FTP session plus log) and 32 directory handles.
FatFs has 100 sharing-lock slots. ARM9 retains bounded paths for open handles and
checks physical ancestor identities before directory moves/removal. Typed unlink
and staged replacement each execute as one serialized ARM9 request; see [FTP](FTP.md).
Failed closes retain native slots/locks until a successful close or shutdown retry.
The ARM11 native adapter latches any failed file/source/directory close, including
root-check directory closes. Core session completion does not erase this latch;
reload refuses to reset native storage while a job is pending/uncollected or
that latch is set. The latch remains until reboot because a later request may
have reused the ARM11 slot while ARM9 still holds the earlier handle.

Recovery tests live ownership, not historical storage outcomes. A past write or
publish error, or an orphaned temporary file on disk, does not prevent a later
rescan when sessions, storage requests, auth allocations and network pools have
all drained. A failed native close still stops recovery. The portable
`recovery_owners_drained()` policy and native adapter failure latch are covered
by separate host regressions.
The 44,608-byte firmware input buffer now uses the existing reserved FCRAM arena;
ARM11 stack guards and the dedicated workspace bounds remain unchanged.

`FtpConfig.root` stores at most 111 ASCII characters plus NUL. Every root component
is checked as an existing directory and against enumerated long names; FatFs stat
alone can echo an alias. SD root uses `sdmc:/`, never drive-relative `sdmc:`.
All operations prepend the validated root after shared virtual-path normalization.
Full-SD/config/log/payload roots are permitted at the operator's request and warn
where sensitive. FatFs's existing origin-directory stat option is enabled.

Uploads stream 1024-byte storage chunks, with bounded receive buffering and TCP
backpressure. In staged mode temporary create, sync, close and replacement precede 226.
Optional direct mode holds a writer handle on the destination, validates REST
under that lock, periodically syncs and retains partial contents after close.
The final truncate/sync/close all complete before 226. MFMT is a serialized
metadata request with explicit file/ancestor sharing checks. Enlarged 1,024-byte
paths and 766-byte listing names use bounded FCRAM session storage; polling and
canonicalization scratch are shared in application context to limit ARM11 stack
use. No FTP polling or canonicalization may recursively reenter those routines.
Downloads require close plus TCP acknowledgment. Receipt, filesystem write/sync,
queued bytes and acknowledged bytes are separate quantities. Details are in [FTP](FTP.md).

ASCII conversion runs in the same application context. Each session reserves a
2048-byte transfer buffer so one 1024-byte filesystem read can expand to NVT
without allocating. Sends and disk jobs remain capped at 1024 bytes. Uploads
retain one CR between calls; separate chunk credit maps converted writes back
to network bytes. Size limits apply to decoded disk bytes. This adds about
32 KiB across the maximum 32 sessions within the reserved FCRAM workspace;
native filesystem/IPC layouts are unchanged. SIZE/REST remain binary-only.

The logger shares the same owner. Header probes chain open/read/close without
allowing FTP to steal a response between substeps. Rotation validates the bounded
reserved namespace, syncs/closes before aging files, checks every mutation result,
and exclusively creates the next file. Active ERROR bytes remain tracked through
sync across rotation. [Logging](LOGGING.md) defines retention and crash limitations.

## Persistent lifecycle

Startup AP absence and link/IP loss use the same rescan/association path. Retries
wait 1 s, 2 s, then at most 5 s until connection or local cancellation; successful
service resets backoff. Individual scan/authentication/DHCP operations time out.
Recoverable failures retain validated firmware and rescan. Known transport/credit
stalls can quiesce and fully bootstrap the radio after clean teardown. Unsupported
hardware, invalid firmware/protocol state and unsafe storage cleanup stop visibly.

Recovery discards old sockets/listeners, IP state and keys, reloads credentials,
obtains fresh on-device entropy and relocks writes. Recent diagnostics use a
16-attempt ring; cumulative 64-bit transfer totals survive its eviction. Healthy
FTP service/transfers have no total time cap; idle/progress deadlines still apply.
The Power off UI action drains FTP and log work, unmounts and powers off. The Server-tab Diagnostics
action appends best-effort diagnostics; there is no separate Stop action.

The ARM11 pump uses the debounced MCU POWER_PRESS interrupt for the UI.
POWER_HELD takes priority even if both events arrive together or the lid is
closed. The [MCU power events](https://www.3dbrew.org/wiki/I2C_Registers)
distinguish the cancellable press from a hardware cutoff that can outlive
button release. Leave the hardware watchdog unchanged.

Emergency shutdown latches cancellation. The session owner stops FTP and
drains accepted storage work. The logger collects outstanding replies while
deferring new writes so closing FTP files can use the shared PXI channel.
Skip the SD root recheck and exit diagnostic dump. Flush, sync and close
queued log output, then send the existing ARM9 PREPARE_POWER request to
retry remaining handles and unmount. This is best effort. A slow card or a
blocked operation can outlast the hardware deadline.

The same latch serves the [battery options](CONFIGURATION.md#battery-protection).
`source/battery_guard.c` is pure policy: each 250 ms status sample passes it
the checked battery level, the charging state and whether the MCU's
low-battery interrupt arrived, together with the two saved options, and it
returns at most one action. A lock or release only changes the native storage
policy (`ftp_native_battery_lock`), which refuses new mutations without
revoking accepted ones and survives reconnects and reloads. A critical
request sets a flag that the next pump treats exactly like POWER_HELD, so
there is one emergency path to maintain. Nothing is evaluated before the
configuration has supplied the options; an alarm that arrives earlier stays
latched in the sampler. Only an interrupt can request the critical action.

Settings previews display/file thresholds immediately. The logger reserves a
replacement ring before a resize is submitted, discards it on failure and
migrates history only on successful Save. Disabling drains the existing writer.
A pending limit change is installed on rotation close, before scanning slots.

## Detailed rationale

Pinned source/register provenance remains in [references](REFERENCES.md),
[SDIO](SDIO.md), [bootstrap](RADIO.md), [network](NETWORK.md) and
[supplicant port](WPA-SUPPLICANT.md). Hardware limits are summarized in
[support guidance](RELEASE.md).

## Client compatibility and filesystem clock

REST uses one consumed marker per control session. Resumed STOR owns a read-only
source plus an exclusive temporary destination, copying at most 1024 bytes per
storage step. Cancellation drains the pending job before closing both handles.
Source closes before accepting the new tail; publication retains the normal
backup/rollback semantics. ARM9 has 65 file slots using a two-word bitmap and 32
directory slots, with 100 FatFs sharing slots. No unbounded allocations are added.
Prefix-written bytes are distinct from network payload accounting.

ARM11 reads the existing MCU RTC API at most once per second in application
context, validates BCD/calendar fields and converts assumed UTC to FAT local time.
It writes one packed 32-bit value in an exclusive 32-byte FCRAM cache line, then
cleans that line. A one-time serialized FCLOCK IPC registers its address on ARM9;
get_fattime invalidates before reading the aligned word. Readers see the old or
new complete timestamp; no multiword synchronization is needed. The line lives
for the payload lifetime, survives network reconnect and is never ARM9-written.
Invalid reads publish zero (unknown), without recursive storage or logger access.
Clock polling uses monotonic time; changing wall time cannot reset network deadlines.
The existing storage owner and asynchronous file-job buffers remain unchanged.

### Listing metadata and current time

FTP STAT/DIRNEXT results carry FAT read-only status, UTC modification time and an
optional cached current UTC sample. `clock_native_utc` reads the last sample from
the existing one-second MCU polling path; metadata formatting never initiates RTC
or filesystem I/O. An invalid sample falls back to an explicit LIST year. Native
FAT/IPC structures are unchanged. LIST first stats its target, then either opens
a directory or emits a single bounded line from that metadata. The session keeps
only its existing 1 KiB output chunk, with ACK-gated completion and normal passive
connection/cancellation cleanup. MLSD remains directory-only. LIST permissions
are application hints, not an authorization mechanism; every mutation still
checks the configured/local unlock and filesystem locks.

## Implementation naming

Current code is named by responsibility: `platform_*` for native clocks, waits
and panic handling; `sdio_*` for host-controller transport; `radio_*` for firmware,
HTC/WMI and scanning; `wifi_*` for credentials, authentication and the connection
session; `net_*` for IP/frame integration; and `tcp_diag_*` / `test_stream_*` for
the finite memory diagnostic. FTP keeps its existing `ftp_*` interfaces.
Build identity macros are `FIRMFTP_BUILD_ID` and `FIRMFTP_SOURCE_SHORT`. Local
libn3ds changes are reproduced by `patches/libn3ds-platform.patch`.

Operator tools are `memory_client.py`, `ftp_read_client.py`, `ftp_fixtures.py`
and the existing read/write `ftp_client.py`. `tests/host/ftp_posix.c` builds the
host adapter `build/host/ftp-posix`. Legacy example configurations live under
`config/legacy/`, named for their purpose. New bundle manifests identify
`product=firmftp`; deployment still understands archived milestone manifests.

Historical test IDs, configuration schemas and filenames used for migration,
fixture manifests, memory/auth protocol magic bytes, and WPA handshake message
numbering remain intact for compatibility or provenance. These are not current
implementation-layer names. Download fixture manifests use
`firmftp-read-fixtures-v1`; the read client also accepts the old schema.

## Local write protection

With write protection enabled, Connect toggles local write permission. When
disabled, native configuration initializes and restores `unlocked` on every
load/recovery; the local toggle is disabled. X has no unlock action.
Relocking clears the shared configuration's `unlocked` flag immediately, so all
sessions reject new STOR, MFMT and management commands. Each accepted mutating
command snapshots authorization through the optional `FtpIo.write_authorization`
callback. Native storage retains this private per-slot grant while the operation
waits, writes, syncs, publishes or cleans up after cancellation. It checks the
configured write permission plus either current unlock or the retained grant.
The core clears the grant at idle/completion and session initialization; it never
revokes an accepted job's buffer ownership. RNFR does not grant write authority;
RNTO is authorized independently. Shutdown retains precedence over UI actions.

## UI storage telemetry

The UI's separate `IPC_CMD9_FSPACE` (`0x4010`) accepts one exactly 32-byte aligned
output and returns cached SD capacity, free space and the dirty state at mount.
ARM9 reads
the existing FatFs owner in application context; normal PXI output cache handoff
publishes the snapshot. ARM11 requests it once at startup and refreshes it
during service when FTP and log storage are idle. The request performs no
disk work and retains no buffers after completion.
The ARM9 main loop runs one optional FAT16/32 scan step after each dispatcher
pass. It uses the existing single filesystem owner with IRQs enabled; pending
commands wait at most the current step (one FAT-sector read plus any dirty-window
flush, under existing disk deadlines). There is no recursive IPC servicing,
second thread, retained IPC buffer or NAND scan. Unmount stops scanning; an I/O
error disables it until remount. FatFs updates the counted prefix through
`put_fat`, accounting for allocations/deletions between steps, and publishes
`free_clst` only on completion. A subsequent normal write sync can persist
the count in FSInfo.
See [UI status](INTERFACE.md).

## Private read-only NAND firmware loader

At startup, before networking, ARM11 pauses/drains file logging and checks the
four fixed SD override names. If none exists, private `IPC_CMD9_NWM` operations
OPEN/READ/CRYPT/CLOSE let ARM9 select the installed NWM content. OPEN receives
only the validated SD key-file path; there is no NAND pathname from ARM11 or FTP.
ARM9 owns the optional SD key database and AES peripheral, reads eMMC through the
existing SDMMC driver without resetting its controller, and briefly mounts FatFs
volume 1. The public mount API still permits only volume 0. Volume 1 reports
write protection and rejects every write/trim request at disk dispatch.

One job is outstanding at a time. Input/output pointers are 32-byte aligned,
range-checked Old-3DS FCRAM buffers; IPC cache maintenance transfers ownership.
CRYPT additionally invalidates its in/out data on ARM9. Reads/decryption are at
most 16 KiB; SDMMC/TMIO keep their bounded waits, AES has a 250 ms deadline and
each NAND operation has a four-second/read-count bound. ARM11 pumps UI while
waiting, drains accepted jobs after cancellation, and unconditionally closes
private NAND state before releasing buffers. AES key-database bytes never cross IPC.

Temporary FCRAM is at most 16 MiB for NCCH plus 8 MiB for expanded `.code`.
The selected four blobs are copied into the persistent 44,608-byte firmware
buffer; temporary buffers are cleared/freed on all exit paths. ARM9 uses a bounded
16 KiB key database working buffer, erased after validation/installation, and
small static metadata/sector buffers. Slot 04/05 keys serve NAND, slot 2C plus
NCCH signature-derived keyY serves standard NCCH sections. Missing SD keys retain
boot-initialized slots; no secrets are compiled into the payload. No persistent
programming or runtime NAND service is available after loader cleanup.

See [firmware](FIRMWARE.md) for the selection table, integrity checks, unsupported
crypto and distinction from a full Nintendo signature-verification chain.

## Private saved-network reader

An omitted/empty INI SSID enables `NWM_OPEN_CONFIG`, a second fixed-file operation
on the same serialized read-only mount. ARM11 pauses logging, reads the bounded
system save, validates its active DISA/DPFS/IVFC/SAVE structure, and extracts the
three Wi-Fi blocks from `/config`. Wi-Fi PMKs cross the private IPC as part of
that save; AES key-database bytes still remain on ARM9. All temporary save data
is wiped before freeing (maximum 4 MiB + 32 KiB), while up to six minimal private
profiles remain in `.ftp_work` for rescans. No NAND volume reaches FTP.

The application lends a bounded scan plan containing its explicit SSID or saved
profile pointers. Radio discovery deduplicates names and probes them in batches
of at most five, on the firmware's allowed channels. Only validated beacons and
directed responses reach the scan observer, which applies the existing security
filter for each configured profile. All batches finish before selection; profile
credentials and paired addressing remain owned by the application throughout.
After scanning, selection copies the chosen SSID and its paired DHCP/static
settings and obtains fresh device entropy using its cached PMK. Unfailed profiles
rank WPA2, WPA, WEP, Open, then signal strength and slot order. Failed joins move to a
bounded oldest-first retry tier; reaching service restores normal priority. The
cache and retry order survive clean radio restarts. An INI SSID bypasses the reader and clears the saved
profile cache. See [saved system networks](SYSTEM-NETWORKS.md) for supported save
layouts, validation/trust limits and evidence.

## Applying live FTP settings

After local INI publication, main applies protection and upload defaults in
application context. STOR captures its mode in both FtpSession and native Storage;
accepted authorization survives protection changes through completion/cleanup.
Endpoint/session changes use an explicit confirmation while FTP is running,
then stop listeners/clients and wait for `ftp_server_drained()` and the native
storage-safe gate. Wi-Fi continues ticking the old FTP sessions to drain storage;
the UI never recursively polls FTP or clears outstanding IPC buffers. Only then
are port/range/session/name fields changed and FTP/mDNS reopened. A chain-operation
deadline reports stalled cleanup without freeing its owners. Shutdown and lost IP
suppress reopening. Listener failure attempts to restore the old runtime endpoint,
while retaining the saved INI and a visible retry state. A local restart preserves
FTP counters within the network attempt; ordinary network reconnects still start
a fresh attempt. File logging, timezone and scrollback are outside this restart.

## Local settings and LCD calibration

`settings.c` is the bounded INI patcher; `brightness.c` validates the pinned
HWCAL backlight record and numeric ranges. Main owns the live preview and saved
preference values plus a private, bounded pending-login edit. LVGL receives
only non-secret snapshots. Its keyboard uses an LVGL textarea and a bounded
validation copy; password mode hides characters immediately. The current
textarea password allocation and validation copy are erased on close, but
LVGL's intermediate reallocations do not guarantee erasure of retired buffers. Done transfers a validated optional edit
once, erasing the UI copy. Cancel/close erases the draft. Main erases pending
credentials on successful publication or shutdown. Neither settings snapshots
nor diagnostics carry passwords.
Save and power off sets a main-owned follow-up
intent; only successful save completion requests the existing safe drain.
Cancel clears that intent without cancelling an accepted filesystem operation;
a save failure leaves the console running.
Both LVGL screens must initialize before mounting SD or starting the service.
Initialization failure uses a minimal text screen and fresh START press for
poweroff; it never enters the application pump. The legacy status dashboard
and text log renderer are removed; exception diagnostics still use the console.
The display driver retains its existing separate top/bottom PWM conversion.
`brightness_native.c` reads the two fixed calibration paths through the private
NAND reader while logging is paused, closes each read, and applies only a
validated record. Calibration is loaded once per boot, independently of whether
Wi-Fi and firmware are explicit SD overrides.

`settings_native.c` owns a cache-line-aligned 320-byte request (192-byte
preferences plus 128-byte optional login edit) and a separate 32-byte reply.
Unused credential fields and trailing bytes must be zero. The request is private
and erased after completion or failed submission, never while ARM9 still owns it.
Submission requires the logger's asynchronous service phase, no pending log job,
and a latched prior FTP completion. `log_native_poll` collects a settings reply
before starting another log job; the error-flush path and pause/shutdown drain
also respect that owner. PXI applies the existing long filesystem response
budget. No accepted buffer is reused before completion, and no save starts
inside paused NAND/configuration work. This phase can be active during scans as
well as FTP service.

The fixed `IPC_CMD9_SETTINGS_SAVE` command is outside donor sequential IDs.
ARM9 validates descriptor shapes, preference values and credential bounds. It
checks the proposed control port, passive range and session count together, and canonicalizes the legacy file-enable alias without duplicates. It owns the entire
read/edit/stage/sync/close/publication transaction without dispatching another
filesystem command midway. Its INI buffers are explicitly erased afterward.
The SD file/ancestor locks and replacement failure semantics are shared with
FTP; no general file path or NAND write is added to the UI IPC contract.

After successful publication, ARM11 replaces only selected fields of the native
FTP configuration in application context. Sessions borrow that configuration.
`ftp_server_credentials_changed` clears partial USER/PASS authorization while
retaining authenticated sessions, in-flight transfers and local write state.
Recovery reloads the saved INI through the existing serialized configuration path.

Saving an endpoint change can restart FTP independently of the logger and Wi-Fi.
Main compares pending values with the current native endpoint for restart guidance.
Numeric/name edits carry bounded non-secret value copies;
shared hostname validation keeps the INI and editor character rules identical.

The native storage adapter fixes its path prefix to `sdmc:/`; configurable export
roots survive only in legacy parser/tool compatibility. GUI saves remove the old
root key and migrate `allow_writes` to `write_protect`. The sixteen preference fields occupy a 192-byte SettingsValues cache-line
envelope, including a 64-byte IANA name; the full request is 320 bytes with
credentials. ARM9 validates the proposed passive range, session limit and control port
together before accessing SD. ARM11 permits intermediate inconsistent port
drafts and refuses Save until the relationship is valid. The normalized
brightness float is finite/range checked, serialized as a decimal without
float printf, and mapped on ARM11 through the validated model limits. No settings
editor reads or changes the NAND Wi-Fi/IP profiles.


Timezone browsing and selection are memory-only. The native loader selects and
validates one TZif view from the embedded data during startup/drained reload.
Bytes live for the whole boot; FtpConfig and the clock borrow the current view
until the next reload. No SD configuration can replace the embedded database. No filesystem I/O or timezone ownership
change occurs in an LVGL callback. After a successful Save, main publishes
the parsed zone to FTP and updates the registered FAT clock word from cached UTC.

## Manual software update ownership

[Updates](UPDATES.md) describes the cross-layer transaction and limits. ARM9's
entry stub captures boot arguments before TCM/runtime initialization into its own
loaded data buffer. The IPC path query returns a bounded copy; install requests
never accept a destination from ARM11. Networking/HTTPS and the complete aligned
download buffer belong to ARM11. TLS runs in application context with finite
buffer/time budgets, and no file I/O occurs in raw TCP callbacks.

The settings adapter serializes both kinds of local mutation and path queries.
Its existing busy/poll contract gates logger and FTP work; result consumption
routes to the correct owner. Once installation is submitted, shutdown/link loss
cannot free the image until ARM9 completes. The cache-aligned manifest envelope
owns complete lines, as do the reply and image. ARM9 revalidates, exclusively
stages, synchronizes, rereads and publishes through the shared filesystem locks.
The buffer is then released and the running program continues until safe shutdown.

TLS/X.509, selected PSA/math and updater text use the existing executable DSP
mapping, as do the primitives only the updater calls: AES-GCM,
ChaCha20-Poly1305, SHA-384/512, ECDSA and DER parsing. Constant strings, widget descriptors, UI/timezone tables, TLS/X.509
metadata, CA roots, AES and curve tables share the existing
512 KiB FCRAM constants reservation; heap, workspace, entries and four FIRM
load addresses are unchanged. Release disables LTO for those explicitly placed
objects so they cannot move back into AXI. Both variants retain map/FIRM guards.

Both CPUs compile every C and C++ object, owned or imported, with warnings as
errors and a 4 KiB limit on any single stack frame (`WARNINGS` in each
Makefile). Debug builds check each function on its own; release also applies
the limit at the LTO link, where inlining has produced the frames that run.
`net_https.o` keeps its stricter 512-byte limit. The exceptions are listed
beside the code in `arm11/lvgl.mk`: two imported ThorVG files with larger
frames (an LZW coder that is never linked, and the outline rasterizer, about
18 KiB per map redraw on the 64 KiB application stack), and three narrowly
scoped diagnostics in imported ThorVG, LodePNG and QR code. A new large local
buffer therefore fails the build; move it to owned heap or workspace storage
rather than raising the limit. The limit bounds one frame, not call depth:
use the [runtime stack measurement](LOGGING.md#runtime-measurements) for the
total.
