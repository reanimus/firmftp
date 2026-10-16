# AGENTS.md — Native 3DS Wi-Fi FTP FIRM

## Mission and working agreement

Implement a standalone, chainloadable Nintendo 3DS `.firm` that initializes Wi-Fi,
joins a configured network, and runs an FTP server for a bounded directory on the
SD card. Work toward running code, not another feasibility report.

The user is the hardware test operator: they can copy SD files, launch the FIRM,
and return observations, photographs, and logs. Do not assume direct access, UART,
JTAG, a modified AP, or automation. Use a supplied test interface only if it exists;
otherwise use the handoff contract below.

Start with the user's console. Record its model and launch method when needed,
without blocking source inspection, host tests, or the initial build. One working
console does not validate other Old/New 3DS or 2DS variants.

The intended result runs without Nintendo's OS/services, Linux, Android, or
DS/DSi/GBA compatibility mode. A small embedded scheduler is allowed. Existing
firmware running inside the Wi-Fi module is allowed; replacing that firmware is
not the objective. `firmftp` is the provisional project name; preserve an existing
repository name and conventions where appropriate.

## Scope and acceptance target

Target one documented console and AP, with reproducible builds and failure
diagnostics. Use these defaults unless the user changes them:

- Station mode on a compatible 2.4 GHz WPA2-Personal/AES access point, configured
  on SD. An isolated open test network is an optional diagnostic, not the finished
  security target. Do not silently downgrade security.
- IPv4, DHCP, and one FTP control session with one data transfer at a time.
  Static IPv4 is a diagnostic option. DNS, IPv6, active FTP, FTPS, SFTP, enterprise
  Wi-Fi, WPA3, and access-point mode are outside the MVP.
- Passive FTP with `PASV` and `EPSV`, directory browsing, binary download, and
  eventually upload. Download-only is an intermediate milestone, not completion.
- A text status screen showing build ID, progress/error stage, connection state,
  IP address, FTP port, export root, and whether writes are enabled.
- Default export root `sd:/ftp/`; configuration, firmware, and logs live outside
  it under `sd:/3ds/firmftp/`. Missing/invalid configuration or root must fail
  closed, never fall back to exporting the whole card.
- FTP writes disabled by default. Enabling writes requires explicit configuration
  and a local per-boot unlock. Require user-supplied FTP credentials with no
  compiled-in default password. Anonymous access, if added, is opt-in/read-only.

UI polish, maximum throughput, Nintendo saved-network settings, sleep/resume,
multiple clients, full-SD export, and GodMode9 virtual drives are deferred. Do not
let these features delay a diagnosable cold-boot radio implementation.

## Reference starting points: inspect, pin, and verify

Source observations checked on 2026-10-06. Branch links are discovery links, not
locks. Inspect and pin actual revisions, record licenses, and use commit-pinned
project citations. None of these observations proves hardware compatibility.

| Reference | Inspect first | Intended use and caution |
| --- | --- | --- |
| [open_agb_firm][oaf] | `.gitmodules`, `Makefile`, ARM9/ARM11 startup and `source/arm11/main.c` | Native FIRM, display/input, configuration, and storage scaffolding. It references `libn3ds`. Reuse native-mode infrastructure, not its GBA transition. |
| [libn3ds][libn3ds] | `source/drivers/tmio.c`, `include/drivers/tmio.h`, `include/drivers/tmio_config.h`, timers, interrupts, IPC, filesystem glue | The inspected TMIO initialization disables SDIO, and its command path applies storage-oriented automatic stop handling. Storage-controller ownership is configurable. Audit before adding SDIO or resetting controllers. [Source][tmio] [Mapping][tmio-config] |
| [Calico][calico] | `source/dev/sdio.c`, `source/dev/ar6k/`, `source/nds/arm7/wifi.twl.32.c`, associated headers and security code | Candidate SDIO/Atheros host stack, not a native-3DS drop-in. `ar6k_dev.c` recognizes several chip identifiers but leaves a firmware-upload placeholder. DSi power, interrupt, DMA, thread, and security integration require review. [Initialization][ar6k-init] [Platform glue][calico-wifi] |
| [Android-Eclair-3DS][android3ds] | `patches/MANIFEST.tsv`, `patches/linux.diff`, `scripts/extract_n3ds_firmware.py` | Secondary-priority implementation reference for 3DS radio bootstrap. The patch contains an NWM firmware-upload path; the extraction script checks a particular blob set. Inspect active code and build selection: the large patch also contains historical comments and experiments. Do not port the whole Linux/Android environment or assume all its claims are established. [Patch][linux-patch] [Extractor][extractor] |
| [GodMode9][gm9] | Startup, SD/FAT integration, diagnostics, read-only extraction workflows | Storage and operator-workflow reference. Do not import its broad write privileges or expose its virtual drives. |
| [lwIP][lwip] | `src/include/lwip/opt.h`, porting documentation, timer and network-interface integration | Candidate TCP/IP stack. `NO_SYS=1` permits the raw callback API, not the socket/netconn APIs. Choose execution architecture accordingly. [Options][lwip-options] [Main-loop guidance][lwip-main] |
| [mtheall/ftpd][ftpd] | Protocol/session handling, filesystem abstraction, platform backends | FTP implementation reference, not an assumed bare-metal networking backend. Audit dependencies and license before reuse. |

Use primary source code and specifications to justify register values, protocol
layouts, initialization sequences, and timing. For undocumented behavior, record
a hypothesis and design a bounded experiment. Never turn a guess into a fact by
copying it into a header. Preserve uncertainty in comments and research notes.

## Non-negotiable safety boundaries

This is a payload, not a firmware installer. Never write NAND/FIRM partitions,
boot configuration, OTP/fuses, radio EEPROM/NVRAM, or permanent calibration.
Do not replace `boot.firm`, change the installed bootloader, format/repartition
storage, or require soldering. Deploy under a distinct payload filename and keep
the user's existing working payloads and normal boot path intact.

Volatile RAM uploads to the Wi-Fi chip and documented operational register writes
are within scope. Distinguish these from persistent programming commands. Unknown
chip/firmware combinations must stop at a diagnosable error before speculative
uploads or register-write sequences. Preserve device calibration and regulatory
settings; do not invent board data, override transmit-power limits, or brute-force
register writes. Necessary existing read-only calibration access is not banned,
but inventory it. Keep runtime NAND access out of the new network/file interface.

Use a backed-up or spare SD card for testing, and disposable files for uploads.
All development/test scripts must use explicit destinations and refuse destructive
operations outside their designated directory. No recursive deletion or card-wide
fill tests. Simulate full-card/write failures on the host first. Do not ask the
user to remove a mounted SD card or intentionally cut power during a write.

Ordinary FTP exposes passwords and contents in plaintext [RFC 2577][rfc2577].
Label it as a trusted-LAN tool; do not enable UPnP, Internet port forwarding, or a
remote shell. Keep Wi-Fi/FTP credentials, keys, firmware dumps, and private network
captures out of Git, build artifacts, public reports, and screenshots. Do not log
`PASS` arguments or key material. Sanitize diagnostic exports; do not turn off
security checks merely to obtain a successful connection.

Keep user-provided Nintendo firmware separate from the source tree and release
archive. Prefer loading validated blobs from SD at runtime so compilation does
not require them. Provide a local extraction/verification workflow when needed;
request file hashes, sizes, and error output, not console secrets or a full NAND
dump. Do not download redistributed firmware packs or silently accept mismatched
blobs. Preserve upstream notices and document the license of every reused source
component, including any Linux-derived code. Do not assume all references share
one license.

## Architecture and implementation rules

### Preserve the platform foundation

Prefer `libn3ds` and the minimal native startup pattern from `open_agb_firm`.
Start from its pinned dependency revisions rather than mixing independently
updated heads. Build the base before modifying it. Preserve the existing storage
placement and startup/interrupt ownership initially.

Default to one ARM11 execution core owning networking, FTP, and UI; retain ARM9
support where the base requires it. Bare metal does not mean ARM9-only. Document
memory regions, linker sections, entry points, stacks, heaps, exception vectors,
cache/MMU state, interrupt owners, timers, and ARM9/ARM11 IPC. Do not assume loader
leftovers supply a working radio, timer, or safe DMA configuration. Do not enter
GBA/DS mode or call Nintendo services such as `soc:U`, AC, or NWM.

Separate platform/runtime, SDIO, bootstrap, Atheros transport/management, security,
TCP/IP, storage, and FTP. Follow existing C/C++ conventions; do not import another
language runtime or a large OS to avoid these interfaces. Never link host-only
test adapters into the target FIRM.

### Choose the concurrency model explicitly

Make a short architecture decision after inspecting the donor driver, before
committing to a socket-based FTP implementation:

- With a single event loop, use lwIP's raw API, queue hardware events, and service
  timers and packets from the permitted application context. `NO_SYS=1` is not a
  way to obtain BSD sockets [lwIP options][lwip-options].
- With a small scheduler, supply real threads, waits, timers, synchronization,
  and the chosen lwIP system abstraction. Keep raw API calls in the required
  core context. Do not fake blocking behavior with busy loops or no-op locks.

Minimize risky driver changes. Neither avoiding a small FTP state machine nor
avoiding a small scheduler justifies a large rewrite. Record and choose one path.

Specify each cross-layer interface's ownership, lifetime, execution context,
maximum size, timeout/cancellation behavior, and error semantics. Track queued,
transmitted, TCP-acknowledged, filesystem-written, and filesystem-synchronized
bytes separately. They are not interchangeable completion conditions.

### Hardware and protocol correctness

Every hardware wait needs a deadline using an independently functioning timer,
a bounded retry policy, cancellation where feasible, and a diagnostic error.
Audit inherited code too. A loop using `WFI` needs a guaranteed wakeup source for
its timeout; a counter checked only after a missing interrupt cannot recover.
An intentional idle loop or terminal panic screen is not a hardware wait.

Keep interrupt handlers short: acknowledge safely, capture bounded state, enqueue,
and return. Do not call FTP, blocking filesystem code, or unrestricted logging
from them. Respect each register's access width and acknowledgment semantics;
avoid read-modify-write on write-one-to-clear or read-side-effect registers.
Dump only known-safe diagnostic registers.

Start with conservative clocks and programmed I/O where practical. Add DMA only
after correctness; document alignment, buffer ownership, cache clean/invalidate,
barriers, physical addresses, and inter-CPU coherency. Do not treat `volatile` as
a substitute for those requirements. Never reset a storage controller as a side
effect of radio initialization without proving isolation.

Bound queues, packet sizes, parser inputs, allocations, and retries. Avoid
unbounded post-startup heap growth. Validate external lengths and arithmetic
before copying; decode wire endianness and alignment explicitly. Test truncated,
oversized, malformed, and duplicate messages. All failure paths must unwind owned
buffers and return an actual error, not a success-shaped stub.

### Radio bootstrap and security

Treat host-controller initialization, target boot firmware, HTC transport, WMI
management, association/security, and IP configuration as separate states with
separate evidence. A chip ID or board-ready flag is not a scan result; association
is not proof of completed WPA negotiation; an IP address is not proof of traffic.

Port the actual SDIO semantics needed by the selected radio: enumeration, direct
and extended transfers, function readiness, byte/block lengths, addressing modes,
mailboxes, interrupts, and recovery. Review automatic CMD12/stop behavior rather
than inheriting SD-memory assumptions. Cross-check the donor [SDIO code][sdio].

Identify the chip and firmware revision before selecting a bootstrap profile.
Inspect and compare Calico's BMI/HTC/WMI path with the active 3DS-specific upload
implementation. Match blob lengths/digests, target addresses, execution address
aliases, host-interest fields, compression, load order, protocol versions,
mailbox block sizes, and HTC credit handling to the selected profile. Put these
relationships in a documented profile, not scattered unexplained constants.

Load only compatible user-provided firmware; bound decompression and target write
ranges. A missing blob or unsupported hash must produce a useful error. Preserve
and use real calibration through a verified path. Do not assume that running a
helper at an arbitrary address is equivalent to the donor's execution sequence.
Successful cold initialization must not depend on HOME Menu having run first.

Inspect who implements EAPOL/key negotiation in the host/firmware pair. Reuse
reviewed authentication/cryptographic code. Provide a documented entropy source
for security-sensitive randomness, not a clock-only seed. Validate replay/state
transitions and key installation; clear keys on disconnect. Limit scanning/TX according
to the established device/regulatory configuration. Never broaden these settings
as an ad hoc fix for a failed scan.

## Milestones and gates

Keep the first unproven hardware layer small. Later host work may proceed, but
integrated gates require their hardware prerequisites. Preserve known-good builds.
The repetition counts below are acceptance targets, not reported test results.

### M0 — Reproducible base and evidence capture

Inspect the repository, record dependency revisions, build the unmodified base,
then produce the smallest native diagnostic payload. Show a unique build ID,
model information where available, progress marker, monotonic uptime/heartbeat,
and local exit control. Read SD configuration and a test file. Write a small
project log/test file only after the storage path has been reviewed.

**Gate:** the user's console boots the identified payload repeatedly; displayed
identity matches the supplied artifact; input/timer/SD diagnostics work; normal
boot is unchanged. Deliver the diagnostic FIRM before attempting Wi-Fi integration.

### M1 — SDIO identification and controlled recovery

Implement radio power/reset/clock and native host-controller setup using verified
sources. Enumerate the device and report SDIO revision, function information,
manufacturer/device ID, and target ID where safely accessible. Add deadlines,
error registers, transfer counters, and a controlled retry or safe stop.

**Gate:** stable identification from three full console power-off launches, no SD
regression, and useful failure output instead of an unexplained hang. Do not
write arbitrary memory merely to create a read/write test.

### M2 — Firmware bootstrap, HTC/WMI readiness, scanning

Implement the required firmware profile and upload path. Validate upload inputs,
complete the boot-interface handoff, establish transport endpoints/credits, and
handle management events. Implement scanning with sanitized results and stages
that distinguish no networks, timeout, malformed response, and unsupported radio.

**Gate:** five consecutive full power-off launches reach protocol readiness and
find the operator's known AP, without first booting Nintendo's OS. Save the chip
IDs, firmware hashes, stage timings, and result for each run. This is the principal
feasibility gate; do not bury it underneath FTP development.

### M3 — WPA2 and bidirectional IP traffic

Implement configured association/security and an lwIP network interface. Handle
frame conversion, ownership, link transitions, DHCP, ARP, ICMP, and a memory-backed
TCP diagnostic. Keep static IP as a separate troubleshooting option, not a silent
fallback that hides DHCP failure. Do not start FTP before the link is usable.

**Gate:** join the documented WPA2 test AP, obtain a DHCP lease, exchange traffic
both ways, and transfer a checksummed memory test stream for at least 10 minutes
without a hang or unexplained buffer growth. A wrong password and unavailable AP
produce bounded, distinct failures. A disconnect invalidates IP/session state.

### M4 — Read-only FTP on SD

Implement the read-only command subset below using bounded file reads and network
backpressure. Keep serving/control processing responsive while SD operations run;
use asynchronous storage, a worker, or suitably bounded operations as required by
the chosen runtime. Retain the memory-backed TCP test to isolate SD regressions.

**Gate:** the same firmware browses and downloads fixtures using a scripted client
and an independent ordinary FTP client. Test empty, small, non-aligned, and at
least one 32 MiB binary file, plus a directory with many entries and spaces in
names. Compare host SHA-256 with the original fixtures. Test cancellation, control
loss, and reconnect. Unauthenticated and outside-root access fail.

### M5 — Opt-in uploads without unintended file damage

Add upload authorization, bounded receive buffering, filesystem error handling,
and temporary-file completion. Initially refuse overwriting existing files.
Uploads must not expose incomplete contents under the final filename or report
success before the filesystem confirms completion. Do not add delete/rename
commands until authorization and path confinement are tested.

**Gate:** local write unlock is required; upload/download round trips match
SHA-256; zero-length and non-aligned files work; write failures and interrupted
transfers do not overwrite existing files; the control session recovers or closes
cleanly. Test failures with a host fake filesystem before any constrained hardware
test. Normal boot and pre-existing SD files remain intact.

### M6 — Integrated reliability and supported release

Add bounded reconnect, passive-listener cleanup, resource accounting, malformed
input handling, and graceful local shutdown. On link loss or DHCP address change,
close old sessions/listeners and reopen only with a valid current interface.
Reject new clients predictably when busy. Keep the UI responsive under load.

**Gate:** 10 cold launches, a 30-minute mixed-transfer session, repeated client
connect/disconnect, and an AP-loss/recovery test pass on the documented hardware.
Record throughput and resource high-water marks without imposing an invented
minimum speed. Repeat read/write integrity tests after recovery. Publish a support
matrix separating tested hardware/APs from unknown combinations. A one-model MVP
is acceptable; a universal compatibility claim is not.

## FTP and filesystem implementation contract

Use [RFC 959][rfc959] for core FTP behavior, [RFC 2428][rfc2428] for extended passive
mode, and [RFC 3659][rfc3659] for implemented listing/metadata extensions. Declare
the supported subset honestly; do not advertise complete FTP conformance merely
because one client works.

Implement this practical minimum in stages:

| Stage | Commands/behavior |
| --- | --- |
| Control/session | `USER`, `PASS`, `QUIT`, `NOOP`, `SYST`, `FEAT`, `PWD`, `CWD`, `CDUP`; correct login enforcement and bounded command parsing |
| Read-only data | `TYPE I` for files, `TYPE A` for listings, `PASV`, IPv4 `EPSV`, `LIST`, `NLST`, `RETR`, `SIZE`; sensible `MODE S`/`STRU F` handling |
| Write milestone | `STOR`; deterministic cancellation via `ABOR` and connection teardown |
| Optional compatibility | `MLSD`/`MLST`, `MDTM`, `REST` for downloads, `OPTS`; advertise only correctly implemented features |

Test the chosen clients' actual behavior, including `TYPE A` before listings.
Implement ASCII file conversion or explicitly reject ASCII `RETR`/`STOR`; never
silently transform binary files. Document any Telnet/urgent ABOR limitations.
Reject active-mode `PORT`/`EPRT`, unsupported TLS commands, and unknown commands
with appropriate negative responses, not fake success. No arbitrary `SITE`
commands, remote execution, memory access, or network-triggered firmware updates.

Parse the control channel as a byte stream: TCP reads are not command boundaries.
Handle split CRLF, multiple commands per receive, partial writes, overlong lines,
embedded NUL/control characters, and closure in every state. Bound command and
pathname length, login attempts, idle time, passive accept time, and transfers.
Preserve spaces in path arguments. Do not introduce URL percent-decoding into FTP
path handling. Avoid echoing untrusted filenames into unescaped protocol replies.

Create passive listeners only for the authenticated session and configured port
range. Use the current interface address in `PASV`; `EPSV` returns the actual
listening port. Accept data connections only from the control peer's address,
expire unused listeners, and never reuse a stale data connection for a later
command. Serialize transfer state and handle clients connecting to the passive
port either before or after the transfer command.

Map FTP `/` to the configured export root, not the SD root. Normalize and validate
paths in one shared routine used by every operation, including metadata/listings.
Reject escaping `..`, drive prefixes, device syntax, embedded separators that
bypass the chosen rules, and overlong paths. Account for FAT case behavior and
short-name aliases in protection rules. Never expose another volume, configuration,
firmware, payloads, or logs through alternate path spellings. Test the final
resolved filesystem target, not just a string prefix.

Keep one filesystem owner or use explicit serialization. Withhold receive-window
credit/backpressure when storage cannot accept more data; never discard accepted
bytes and still report success. Use bounded chunks, not whole-file RAM buffers.
Check short writes, sync/close errors, and file size limits before reporting a
successful transfer. For upload completion, write a unique temporary file inside
the allowed destination area, synchronize/close, and then publish the final name
using supported filesystem operations. A rename is not a promise of power-loss
atomicity; document recovery limitations. Clean up only project-owned temporary
files, and never delete user data just because it resembles a temp name.

## Hardware-test handoff contract

Minimize the operator's burden. One request should answer one uncertainty or a
small, clearly identified group of independent checks. Reuse already supplied
model/AP information; do not repeatedly ask for the environment. Never request
hardware testing of an artifact that did not actually compile and package.

For each test, provide a fresh `TEST_REQUEST.md` with this structure:

```text
Test ID / milestone:
Question or hypothesis:
Source revision / dirty-tree patch digest:
FIRM filename / byte size / SHA-256:
Build mode / embedded build ID:
Dependencies / expected firmware profile and hashes:
Changed since last known-good build:
Console and launch method needed:
AP/security/channel settings needed, if relevant:
Exact SD files and destinations (no secrets in the example):
Preconditions and permitted writes:
Numbered launch and client-test steps:
Expected on-screen stage sequence and pass condition:
Timeout/failure checkpoints and what to photograph or save:
Safe exit, recovery, and rollback steps:
Requested result fields:
```

Include exact commands for the host's available tools, or a supplied script with
`--help`. Do not assume the operator uses Linux. Prefer a portable Python test
client once useful. Never require actual passwords in shell history or a public
report; prompt locally or read an ignored local config. Packet capture and AP
logs are optional aids, not prerequisites for every test.

A cold-launch request means fully power off, then launch the payload directly
through the existing loader without visiting HOME Menu or compatibility modes.
Record the procedure; do not equate a warm relaunch with a cold-start test. Do not
require battery removal. Distinguish an operator's power-off observation from
proof of the radio's internal state, which the driver must establish itself.

Maintain readable screen checkpoints before and after risky operations. Provide
a bounded RAM log and counters; flush logs from a safe context only when storage
is healthy. Panic output should preserve the last stage and relevant exception
state without relying on Wi-Fi or recursively writing through a failing SD path.
A screen photo must be enough to identify where early boot stopped. Do not assume
RAM logs survive reboot unless that mechanism has actually been implemented and
validated.

Use this result schema in a template or portable capture tool:

```text
test_id:
artifact_sha256 / displayed_build_id:
console_model / loader_version:
launch_type_and_steps:
firmware_profile_and_hashes:
ap_model / security_mode / band / channel (when known):
client_os / client_and_version:
last_stage / displayed_error / elapsed_time:
expected_result / observed_result:
file_hash_results / byte_counts:
photo_and_sanitized_log_paths:
recovery_result / repeat_count:
```

Classify evidence as `SOURCE_REVIEWED`, `HOST_TESTED`, `BUILD_VERIFIED`,
`HARDWARE_PENDING`, `HARDWARE_PASS`, or `HARDWARE_FAIL`, with test IDs. A mock,
emulator, successful compile, or upstream README is not a physical-console pass.
When hardware feedback is needed, deliver the artifact and request, mark the gate
pending, and continue only independent host work. Do not invent a test result or
build increasingly speculative layers on top of an unresolved failure.

## Build, test, and repository workflow

Inspect existing instructions and user changes first. Do not overwrite unrelated
work. Keep upstream modifications minimal and distinguish imported source from
local changes. Use pinned submodules, vendored snapshots, or reproducible patches;
normal builds must not fetch a floating branch. Review downloaded build scripts
before executing them. Do not install system packages or modify the user's
machine without the required permission.

Provide the following command interface, or document equivalent existing targets.
These are targets to implement, not a claim that they already exist:

```text
make doctor       # Report required tools and exact versions; fail actionably.
make              # Build the debug native FIRM and symbol/map artifacts.
make release      # Build the release native FIRM with the same safety boundaries.
make test-host    # Run hardware-independent unit and integration tests.
make package      # Produce the current test bundle and manifest, without secrets/blobs.
```

Capture compiler, linker, FIRM packager, and supporting-tool versions. Follow the
base's actual prerequisites. Validate linker maps, FIRM headers, section sizes,
load destinations, entry points, and CPU/ABI settings; do not silently require
instructions or resources from an untested hardware model.

A test bundle should contain the FIRM, SHA-256 manifest, matching ELF/map/debug
information, source/dependency/tool versions, sanitized example configuration,
SD layout instructions, and `TEST_REQUEST.md`. Record whether the source tree was
dirty and identify its patch; do not label an arbitrary binary solely by a clean
commit hash. Prevent stale binaries from being packaged after a failed build.
Keep user firmware as an explicitly separate local runtime requirement. CI must
build and test everything possible without private blobs or credentials.

Add host tests while implementing each portable layer, especially:

- Configuration parsing, defaults, invalid sizes, secret redaction, and supported
  firmware-profile selection. Extraction must reject malformed/truncated input,
  excessive decompression, and unexpected hashes without producing partial output.
- SDIO command construction and timeout logic using a fake clock/controller;
  BMI/HTC/WMI frame decoding and length/credit accounting using synthetic fixtures.
  Mocks test logic, not electrical timing or real compatibility.
- FTP stream parsing and session transitions, passive connection lifetime,
  authentication, root confinement, FAT aliases where relevant, and interrupted
  uploads using a fake filesystem with short-write/sync/error injection.
- End-to-end host protocol tests against the actual portable FTP state machine,
  not a separate replacement server. Add sanitizers and bounded fuzz tests for
  untrusted parsers when supported by host tools.

The hardware client should generate deterministic binary fixtures, upload and
retrieve them, compare SHA-256, record timing/byte counts, and limit cleanup to a
unique test directory. Before M5 it must not attempt writes. Client cancellation,
server errors, and failed hashes must return a failing process status rather than
be summarized as success. Record coverage gaps explicitly.

## Persistent notes and session completion

Keep this file stable as the working contract. Create and maintain small,
repo-appropriate documents for evolving state:

| File | Contents |
| --- | --- |
| `docs/STATUS.md` | Current gate, passed/failed/pending evidence, known-good build, concrete blockers, next smallest experiment |
| `docs/ARCHITECTURE.md` | CPU/resource ownership, memory/concurrency decisions, interfaces, shutdown/recovery behavior |
| `docs/REFERENCES.md` | Commit-pinned sources, reused files/licenses, hardware facts versus hypotheses, firmware-profile provenance |
| `docs/TESTING.md` | Reproducible build/deploy/client commands, safety procedure, sanitized test-result index and support matrix |
| `TEST_REQUEST.md` | Only the current operator request; archive prior sanitized requests/results under `tests/hardware/` |

End each session with actual changes, build/test commands and results, the ready
artifact, and the next observation or blocker. Report failures and unrun tests.
Scaffolding and success-returning stubs are not completion. Missing tools or test
feedback are specific blockers, not reasons to substitute another feasibility essay.

**First execution:** inspect the repository and references, establish a pinned
build, and implement M0 with useful diagnostics and its first test handoff. A
brief source/architecture note should support that artifact, not replace it.

**Done means:** M0–M6 pass on the documented target, including cold boot, WPA2,
DHCP, passive FTP download and opt-in upload, integrity checks, bounded failures,
recovery, and unchanged normal console boot. The repository contains rebuildable
source, attribution, operator instructions, evidence, and explicit limitations.
Unverified models, APs, firmware versions, and performance remain unverified.

## Source links

[oaf]: https://github.com/profi200/open_agb_firm
[libn3ds]: https://github.com/profi200/libn3ds
[tmio]: https://github.com/profi200/libn3ds/blob/master/source/drivers/tmio.c
[tmio-config]: https://github.com/profi200/libn3ds/blob/master/include/drivers/tmio_config.h
[calico]: https://github.com/devkitPro/calico
[sdio]: https://github.com/devkitPro/calico/blob/master/source/dev/sdio.c
[ar6k-init]: https://github.com/devkitPro/calico/blob/master/source/dev/ar6k/ar6k_dev.c
[calico-wifi]: https://github.com/devkitPro/calico/blob/master/source/nds/arm7/wifi.twl.32.c
[android3ds]: https://github.com/Octoblimp/Android-Eclair-3DS
[linux-patch]: https://github.com/Octoblimp/Android-Eclair-3DS/blob/main/patches/linux.diff
[extractor]: https://github.com/Octoblimp/Android-Eclair-3DS/blob/main/scripts/extract_n3ds_firmware.py
[gm9]: https://github.com/d0k3/GodMode9
[lwip]: https://github.com/lwip-tcpip/lwip
[lwip-options]: https://github.com/lwip-tcpip/lwip/blob/master/src/include/lwip/opt.h
[lwip-main]: https://github.com/lwip-tcpip/lwip/blob/master/doc/doxygen/main_page.h
[ftpd]: https://github.com/mtheall/ftpd
[rfc959]: https://www.rfc-editor.org/info/rfc959/
[rfc2428]: https://www.rfc-editor.org/info/rfc2428/
[rfc3659]: https://www.rfc-editor.org/info/rfc3659/
[rfc2577]: https://www.rfc-editor.org/info/rfc2577/
