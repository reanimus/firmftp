# Build, deployment and testing

## Latest focused hardware evidence

[NAND-002](../tests/hardware/NAND-002-result.json) passed installed NWM loading
with boot-initialized keys; [NAND-003](../tests/hardware/NAND-003-result.json)
passed loading with one explicit AES key entry applied. Both used debug build
`3fdc0c769805` on the documented retail 3DS XL and reached FTP browsing. Evidence
is limited to the recorded observations; other models/crypto remain unverified.
Those NAND requests are complete. The temporarily moved keys/firmware
have been restored, so the explicit SD firmware set takes precedence again.

To repeat these checks, preserve the SD firmware under a fresh backup name and
use a validated `nand_keys_path` or the default `sd:/gm9/out/aeskeydb.bin`.
See [firmware loading](FIRMWARE.md) and the archived
[boot-key](../tests/hardware/NAND-002-request.md) and
[explicit-key](../tests/hardware/NAND-003-request.md) requests. Host tests alone
cannot establish hardware AES correctness or compatibility with other variants.

## Static IPv4 hardware evidence

[STATIC-IP-001](../tests/hardware/STATIC-IP-001-result.json) passed static IPv4
startup and FTP browsing on debug `56169cfa6dbd`. With the gateway omitted, the
configured address became ready at 12.965 s; DHCP stayed off, two listings
completed, and service stopped with the address cleared. No ERROR logs or IP
conflicts. The operator reports everything working correctly.

The [archived request](../tests/hardware/STATIC-IP-001-request.md) describes the
focused procedure. The log does not show a file download/hash check, a nonzero
gateway test or AP-loss recovery. Cold-launch and normal-boot steps were not
separately confirmed. No repeat is requested for this scoped pass. Host coverage
additionally includes DHCP/static switching, static address conflicts,
no-gateway/routed behavior, actual-lwIP FTP transfers and listener/storage cleanup.

## Reproducible build

Run from the repository root:

```sh
git submodule update --init --recursive
make deps
make doctor
make test-host
make
make release
make package
# Or build/test/package release mode:
make package-release
```

The Python wrapper selects the pinned local `3dsfirmdev:latest` devkitPro container
when devkitARM is not installed directly. It verifies the container identity and
never pulls a floating image. The underlying container can also run
`container run --rm -v "$(pwd):/app" -w /app 3dsfirmdev:latest make`.
Tool/version details are recorded in each build manifest; dependencies and source
pins are in [dependencies.json](../dependencies.json). Builds do not require private
Wi-Fi firmware or credentials.

`3dsfirmdev` is the local development image. GitHub Actions uses its separately
pinned public devkitPro image and builds the FIRM helper tools from the pinned
submodules; see [the workflow](../.github/workflows/build.yml).

Submodule initialization is the explicit network step. Ordinary builds never
fetch; they prepare exact selected files and apply the recorded local patches to
ignored `libraries/` copies, leaving upstream checkouts clean. See
[dependency maintenance](DEPENDENCIES.md). Complete source bundles already contain
the verified selected copies and build offline without Git submodule initialization.

`make` and `make release` validate FIRM headers, hashes, entries, load addresses,
linker maps and memory budgets. Build debug/release sequentially: intermediate
objects are shared. `make test-host` uses ASan/UBSan and the production portable
state machines, native bindings with fake devices, actual lwIP TCP flows and
configuration/provisioning tools. Mocks do not validate electrical timing.

For C/C++ maintenance, run `make format` and `make check-format` with the pinned
clang-format version. CI checks the same owned-source scope independently of the
native compiler job. Python, generated vectors and upstream dependencies are
excluded; see [coding style](CODING_STYLE.md).

`make package` requires matching source/build/test identities. `dist/<build-id>`
and its ZIP include the FIRM, ELF/maps, source and patch, pinned dependency/tool
versions, sanitized template, documentation/history, public hardware evidence,
manifests and artifact-specific TEST_REQUEST. `make package-release` creates the
release-mode equivalent. After separately building and testing, the equivalent
packaging commands are `python3 tools/package.py --mode debug` and
`python3 tools/package.py --mode release`; these refuse stale build/test identities.
Each bundle gets a generic, artifact-scoped smoke procedure whose dependency and
firmware inventory comes from the canonical JSON files. Packaging never rewrites
the workspace's active `TEST_REQUEST.md` or changes completed evidence. Prepare
that file explicitly when requesting a focused operator test.

Before rebuilding a deployment candidate, refresh the exact-hash cleanup list:

```sh
python3 tools/payload_history.py --bundles dist --history config/payload-history.json --write
```

The helper verifies each local FIRM against its bundle manifest, preserves existing
identities/roles and refuses conflicts or symlinks. Omit `--write` to inspect only.
The updated history is a build input; it must precede build/test/package.
Private inputs and firmware are excluded. Bundles are immutable; do not reuse a
build ID to package changed contents. A failed build cannot package stale artifacts.

## SD deployment

Use a backed-up/spare SD mounted at an explicit destination:

```sh
python3 tools/prepare_sd.py --bundle dist/<build-id> --sd-root /Volumes/Depth --reuse-config
```

Prepare the private [configuration](CONFIGURATION.md) and validated
[firmware](FIRMWARE.md) first. The helper preserves existing configuration, firmware,
boot.firm and unrelated payloads. It provisions the configured export directory,
verifies copies and prunes only exact filename/size/hash matches in the bundle's
project payload history. `--keep-old` disables pruning. Archived bundles remain
available for rollback; restore their compatible private INI before deployment.

Eject normally before inserting into the console. Cold launch means full power-off
and direct launch through the existing Luma chainloader without visiting HOME Menu.
It does not mean warm relaunch, and does not require battery removal. Compare the
displayed build ID with the request. Never remove mounted media or cut power during
writes. START is the normal drain/sync/unmount/power-off path.

## Transfer client

For the current integrated check, use the new mixed runner below. The older
`ftp_client.py` interruption/recovery assertions assume staged uploads; do not
use that write workflow with `upload_mode=direct`.

Prepare a unique disposable fixture folder under the selected root (host directory
must be new). This example matches full-SD export:

```sh
python3 tools/ftp_client.py prepare --sd-root /Volumes/Depth --export-root sd:/ --host-dir local/my-test
python3 tools/ftp_client.py run --manifest local/my-test/manifest.json --report local/my-test/result.json
```

The client prompts privately for IP/credentials. Keep writes locked until it confirms
rejection and asks for X. It checks empty/small/non-aligned/32 MiB binary round trips,
concurrent transfers, hashes, reserved names, abort, control loss, resets, connection
churn and malformed input. Failures return nonzero and preserve partial evidence.
Test writes remain in the generated directory; nothing is recursively deleted.
Expected reset/malformed-command warnings belong to these deliberate probes.

Use `--readback-only` only when the manifest's uploaded files already exist. Optional
`--soak-seconds 1800` and `--recover` are separate acceptance exercises; do not add a
prolonged outage to an unrelated check. The recovery prompt needs only an observed
network-loss/seeking state before restoring the AP. Keep the host interface stable.

Optional macOS packet capture appends `--capture local/my-test/capture-001`, a new
private directory. Only tcpdump uses sudo; the client remains unprivileged. Capture
uses the route's interface unless `--capture-interface` overrides it, filters console
TCP traffic, and bounds storage to two 64 MB files. It contains plaintext secrets;
never publish raw captures. Packet traces/AP logs are optional aids, not prerequisites.

## Logging test

Use the current [TEST_REQUEST](../TEST_REQUEST.md), which identifies the exact
artifact and configured limits. Rotation can be exercised quickly with a small
file limit and explicit L+R snapshots; do not generate a card-fill test or run
normal service at DEBUG unnecessarily. Retained files are `events.log` and numbered
older files; legacy build-named logs remain intact. See [logging](LOGGING.md).

## Integrated mixed reliability check

[REVIEW-RELEASE-001](../tests/hardware/REVIEW-RELEASE-001-result.json) passed on
release `ac6ba6670f88`: confirmed cold launch using NAND NWM v11264, saved
WPA2/DHCP, one concurrent binary/ASCII round (16.088 seconds), retained sentinel
SD readback, clean shutdown and normal boot. One initial connection attempt
disconnected before a successful retry. No AP outage was requested. The temporary
SD firmware override rename was restored and its four hashes verified.


[REVIEW-VALIDATION-001](../tests/hardware/REVIEW-VALIDATION-001-result.json) passed
on debug `ac6ba6670f88`: confirmed cold launch, 73.178-second mixed window, ten
checked binary/ASCII jobs including post-recovery checks, old-session invalidation,
write relock, retained-file SD readback and clean shutdown/normal boot. Recovery
took 68.558 seconds from detected loss. Firmware used the SD override; NAND saved
network loading passed. This is a short regression, not a new 30-minute soak.


RELIABILITY-001 completed the 30-minute mixed soak on unchanged
`firmftp-debug-b7166b1b6a07`: 82 rounds, 246 passing jobs (123 binary / 123 ASCII).
Its recovery phase stopped at a faulty passive old-socket check, although the
console recovered FTP readiness after 69.213 seconds. RELIABILITY-002 subsequently
passed the short recovery procedure on the same FIRM: fresh login, old-session
invalidation, write relock and renewed binary/ASCII integrity. Native readiness
returned after 69.535 seconds. No repeat or redeploy is requested.
The [archived request](../tests/hardware/RELIABILITY-002-request.md) contains exact
identity, safety and recovery steps. For a future regression run, from the repository
root after cold launch and X unlock, with other clients disconnected and a fresh report:

```sh
python3 tools/reliability_client.py --seconds 0 --workers 3 --upload-mode direct --recover --build-id firmftp-debug-b7166b1b6a07 --report local/reliability-regression/result.json
```

The runner creates one unique parent and runs the actual ASCII and binary
cancellation/integrity clients in concurrent child directories. Successful children
remove their exact files and empty directories; failures retain evidence. Active
fixtures stay under 16 MiB rather than growing with each round. It periodically
checkpoints a sanitized report with totals and at most 32 recent job results.
Readback mismatches, unexpected replies and interrupted checks fail the process.
Short `--seconds` runs are explicitly distinguished from a 30-minute pass.
Zero runs one mixed round; use 1800 for a future full soak with a fresh report path.

After the soak, it waits for operator readiness before opening a timed upload.
The operator briefly restarts the AP, observes loss/seeking and waits for FTP ready.
No prolonged outage is required. The client first verifies a fresh login, then
sends a harmless NOOP on the old control connection and requires EOF/reset within
five seconds and 4096 reply bytes. Passive recv can wait forever after teardown
packets are lost during an outage. A successful old NOOP, timeout or transfer error
alone is insufficient. A changed DHCP address can leave the old address unreachable;
that probe then remains unverified/fails even when the distinct fresh-login check
passes. Recovery must relock writes.
Direct-mode interrupted bytes must match the sent prefix; staged mode must not
publish that file. After X re-unlock, both client check types run again and the
sentinel is rechecked. The small parent/recovery fixtures remain for SD inspection.

`--upload-mode` must match INI; `--recover` is optional and omission is recorded as
NOT_RUN. Credentials are prompted privately. Host tests use real C-core sockets
and process restart for both upload modes, plus failure/privacy checks; they do
not establish physical AP recovery. The completed soak is recorded in
[RELIABILITY-001](../tests/hardware/RELIABILITY-001-result.json), and recovery in
[RELIABILITY-002](../tests/hardware/RELIABILITY-002-result.json). The separate
ten-explicit-cold-launch record remains pending. A changed DHCP address is normal
recovery, not an additional release gate; the old-address probe limitation above
does not imply another native recovery mode. See [release acceptance](RELEASE.md).

## Hardware evidence and support

| Area | Recorded evidence / scope |
| --- | --- |
| Console/loader | 3DS XL, Luma3DS 13.4; other models/loaders unverified |
| AP/security | Two TP-Link Omada EAP660, mixed WPA2/3 SSID, WPA2-CCMP 2.4 GHz on console |
| Refactored release | [NAMING-001](../tests/hardware/NAMING-001-result.json): release 5c794d7df4c4 passed startup, concurrent binary/ASCII integrity, group rekey, SD readback and service shutdown; not a new soak or AP-loss test |
| Earlier release candidate | [RELEASE-CHECK-001](../tests/hardware/RELEASE-CHECK-001-result.json): release 63abf930fc76 passed startup, browsing, concurrent binary/ASCII jobs, SD readback and shutdown |
| Native base/SD/SDIO | M0/M1 passes in archived results |
| Bootstrap/scanning | M2-005/006 complete the documented scan/repeatability evidence |
| WPA2/IP | M3-007 checked 601-second stream with GTK renewal; M3-009 wrong-key; M3-011 passphrase; M3-014 device entropy |
| Return to WPA2 | [WPA2-RESTORE-001](../tests/hardware/WPA2-RESTORE-001-result.json): debug e164b29ab060 loaded one saved WPA2/AES profile from NAND, DHCP/login/listings and clean teardown passed; no file transfer integrity check in this run |
| Legacy Wi-Fi | TKIP-KEY-ORDER-001 and LEGACY-WIFI-AES-001: WPA1/TKIP and WPA1/AES initial keys, static IPv4 and FTP traffic passed on `5145d50dab1e`; legacy AP model unrecorded. WEP-KEY-LIFETIME-001: explicit WEP-128/open-system/slot 0/static IPv4 passed login/listings/download and clean teardown on `e164b29ab060` (FreshTomato); no independent download hash supplied. WPA2/TKIP, other WEP configurations and legacy rekey pending. |
| Downloads/performance | M4-005 four-bit SDIO pass, 454.4 KiB/s observed on that run |
| Uploads | M5-002 integrity/interruption checks; M6-ROOT-001 later full round trips |
| Recovery | M6-003/004 passes on their artifacts; RELIABILITY-002 passes on b7166b1b6a07, including stale-control invalidation, relock and renewed binary/ASCII integrity |
| Mixed soak | RELIABILITY-001: 1813.146 seconds, 246 verified jobs; recovery checks completed separately in RELIABILITY-002 |
| Persistent lifecycle | Host tests cover indefinite rescan/teardown; latest artifact checks are scoped smoke tests, not a repeat of the earlier soak/recovery evidence |
| Full-SD root | [M6-ROOT-001](../tests/hardware/M6-ROOT-001-result.json): eight checks, five round trips, direct SD hashes, startup warning |
| File management | [FILE-MGMT-001](../tests/hardware/FILE-MGMT-001-result.json): seven checks in 49.289 s; replacement, early ABOR, moves, typed removal, open-file/ancestor locks, cleanup; no ERROR records |
| Rotating log | [LOG-ROTATE-001](../tests/hardware/LOG-ROTATE-001-result.json): three files within 4096-byte cap, ordered records/shutdown, six verified downloads, legacy files preserved; across-boot/failure cases host-tested |

M6-ROOT-001 completed in 294.766 seconds; its 32 MiB upload/download measured
191.72/290.72 KiB/s. Performance is observation, not a required minimum or universal
claim. M6-LOG-008 readbacks passed after an earlier reset; adapter insertion during
the failed run is a hypothesis consistent with passive same-peer enforcement,
not a proven cause. The latest 30-minute soak passed; the complete gate still
needs the ten-cold-launch evidence; post-recovery client checks passed.
Explicit cold/normal-boot observations are recorded only
when actually supplied, not inferred from a generic “done.”

Sanitized JSON results/logs and original requests live under
[tests/hardware](../tests/hardware/). [Status](STATUS.md) names the current candidate
and next check; the [archived test history](history/TESTING-2026-10-10.md) preserves
all earlier procedures and outcomes without presenting them as current instructions.

## File management candidate

`python3 tools/file_management_client.py --report local/file-management-001/result.json`
prompts privately for address/credentials. Start with writes locked; it checks
refusals, then prompts for X unlock. The client exclusively creates one unique
`firmftp-management-<id>` directory, tests create/move/delete, replacement including
empty files, interrupted replacement, open-file/ancestor locks and readback hashes.
Successful cleanup deletes only its explicitly named files/empty directories;
failures retain the disposable directory for inspection. No AP outage is needed.
The current [request](../TEST_REQUEST.md) identifies the artifact and rollback.

FILE-MGMT-001 passed on `firmftp-debug-651a86b1ff87`; see the result above for exact
coverage. The interrupted replacement logged zero bytes written. Ordinary-client
UI compatibility and explicit cold/normal-boot observations were not reported.
The workflow remains available for future changes; this completed check does not
require another launch.

## Client compatibility candidate

### Independent ordinary client: Transmit

TRANSMIT-001 (2026-10-15) tested Transmit 5.11.7 (821687), macOS 27.0.1,
using the real UI against `b355cb031ab2`. The validated configuration is **two
simultaneous transfers, Binary mode**, passive FTP, direct uploads and local X
write unlock. The server was configured with four sessions. Client transfer
parallelism must leave room for browser/control sessions; the client's original
five-transfer setting produced 421 and an incomplete batch. Binary mode avoids
Auto choosing unsupported ASCII file transfers for text extensions.

Nested/empty/Unicode file transfers, shorter replacement, rename/move and a
32 MiB interrupted-upload resume passed with SHA-256 readbacks. Cancellation
required automatic reconnection after a malformed-command response; clean
same-session abort interoperability is not validated. LIST -a/-al fell back to
plain LIST successfully; unsupported SITE CHMOD did not prevent completion.
Metadata dates were displayed, but original upload timestamps were not preserved
and no MFMT was observed. Download resume and UI deletion remain untested.
Original client settings were restored after testing. The disposable folder
`/firmftp-transmit-1069f17ddd3b/` remains on SD for inspection.
[Results and hashes](../tests/hardware/TRANSMIT-001-result.json),
[sanitized console log](../tests/hardware/TRANSMIT-001-console.log).

### Transmit cancellation/resume follow-up

TRANSMIT-ABORT-002 is **HARDWARE_PASS** on `02a4ca9adf06` (2026-10-15).
Actual UI cancellation for downloads and uploads returned 426 then 226 without
malformed-command responses or reconnection. REST resumed at 24,271,872 bytes
for download and 6,327,296 bytes for upload; both complete 32 MiB readbacks matched
SHA-256 and direct SD reads. The console log shows a single client/login across
all operations. Local write lock refusal/unlock also passed. Transmit settings
were unchanged and one TYPE I transfer ran at a time; this does not retest the
earlier five-transfer capacity failure. UI cancellation entries display generic
incomplete-transfer messages, while the transcript explicitly confirms successful
ABOR. The operator completed safe shutdown, normal boot and SD remount; no console
errors, and written/synced totals both 33,554,432 bytes. No repeat is requested.
[Result](../tests/hardware/TRANSMIT-ABORT-002-result.json),
[transcript](../tests/hardware/TRANSMIT-ABORT-002-transcript-excerpts.txt),
[console log](../tests/hardware/TRANSMIT-ABORT-002-console.log).

### Scripted compatibility checks

CLIENT-COMPAT-001 is **HARDWARE_PASS** for all six focused client checks (0.892 s).
[Result](../tests/hardware/CLIENT-COMPAT-001-result.json). The procedure below is
retained for reproduction; no repeat is requested. Set
`timezone_offset_minutes` to the offset used for local FAT times; it defaults to 0.
The operator confirmed that the raw RTC was synchronized to UTC before this run;
future runs likewise require an independently UTC-synchronized RTC.
Cold-launch the artifact named in [TEST_REQUEST](../TEST_REQUEST.md), then run:

```sh
python3 tools/compatibility_client.py --report local/client-compat-001/result.json
```

It prompts privately, requires local X unlock, and creates/removes only its own
unique directory. It checks UTF-8, machine-readable metadata, resumed transfer
hashes, offsets and preserved contents after refusal. Timestamp consistency is
checked separately from real-world clock accuracy. Use START and remount SD afterward.
[Build/host evidence](../tests/hardware/CLIENT-COMPAT-BUILD-001.json).

## Extended compatibility and direct-upload recovery

CLIENT-COMPAT-002 passed all four checks on `b355cb031ab2` in direct mode, including
Unicode file logs and full FAT leaf capacity. The earlier MKD 451 did not recur;
its cause is unresolved. [Result](../tests/hardware/STORAGE-ERROR-001-result.json).
UPLOAD-RESUME-001 also passed both phases: an identical 65,537-byte prefix after
shutdown/reboot and a complete 262,162-byte resumed file with matching hashes.
Cleanup and separate boot logs are recorded. No repeat is requested.
[Resume evidence](../tests/hardware/UPLOAD-RESUME-001-result.json).
The original handoff's total-size description was off by one; the fixture and
report correctly contain 262,162 bytes. Sudden power loss remains untested.

`compatibility_extras_client.py --report <fresh.json>` checks MFMT, full FAT
Unicode leaf capacity and deep paths. `upload_resume_client.py --report <prepare.json>`
retains a deliberately interrupted upload; after safe START shutdown/cold launch,
run it again with `--resume-from <prepare.json> --report <resume.json>`.
The latter requires `upload_mode=direct` and local X unlock on each boot.
Both scripts prompt for credentials, restrict writes/cleanup to unique test
folders and compare exact file bytes/SHA-256. The timestamp fixture uses a known
UTC value and verifies FAT's two-second rounding, independently of RTC accuracy.
See current `TEST_REQUEST.md` for the artifact identity and complete procedure.

When rolling back to a build before direct-upload support, remove `upload_mode`
from the private INI: older parsers reject this new key. Omitting it on the current
build selects staged mode. Preserve the remaining configuration bytes.


## FTP control interoperability

FTP-INTEROP-001 is **HARDWARE_PASS** on `02a4ca9adf06` (2026-10-15): all six
checks passed in 23.905 s, both readback hashes matched, and cleanup was verified
on SD. The console log confirms same-session cancellation and orderly QUIT upload
completion, no errors and equal written/synced totals at shutdown.
[Result](../tests/hardware/FTP-INTEROP-001-result.json),
[log](../tests/hardware/FTP-INTEROP-001-console.log).
No repeat is requested. For reproduction, use the exact compiled bundle in the
[archived request](../tests/hardware/FTP-INTEROP-001-request.md), cold-launch and
unlock writes with X, then use a fresh report path:

```sh
python3 tools/ftp_interop_client.py --report local/ftp-interop-001/result.json
```

The client prompts for credentials and keeps them and addresses out of its report.
It verifies command aliases/LF endings, literal LIST paths, Telnet-framed ABOR
followed by a readback on the same control connection, and QUIT during an upload
followed by verified readback on a fresh session. It writes only within a new
unique directory and cleans up exact owned paths after success; retain it on
failure. The fixture is approximately 2 MiB. Use START and remount afterward.
The script does not reproduce TCP urgent signaling itself; actual lwIP host tests
cover urgent-marked payload. TRANSMIT-ABORT-002 subsequently passed actual client
cancellation/resume on the same build; exact TCP wire framing remains uncaptured.

## Literal listing compatibility

FTP-LISTING-001 is **HARDWARE_PASS** on `b043b4ce6a64` (2026-10-15): all six
checks passed in 1.155 seconds, including recent-time/old-year dates and MLSD.
The fixture hash and SD cleanup were independently verified. The matching log
records 4,113 bytes written and synced, shutdown, no errors and only the expected
full-SD export warning. [Result](../tests/hardware/FTP-LISTING-001-result.json),
[log](../tests/hardware/FTP-LISTING-001-console.log).
The [archived request](../tests/hardware/FTP-LISTING-001-request.md) identifies the
exact artifact. No repeat is requested. To reproduce after launch and X unlock,
run from the repository with a fresh report path:

```sh
python3 tools/ftp_listing_client.py --report local/ftp-listing-001/result.json
```

The client privately prompts for address/credentials, creates one unique directory,
uploads a 4,113-byte fixture, checks literal single-file/directory listings and
permissions, applies a 2001 timestamp to that file, checks MLSD, verifies refusals
and same-session recovery, then downloads and hashes before exact-path cleanup.
It records the initial date form; an unavailable RTC legitimately displays a year.
No media fault injection or long soak is requested. Missing/read-only/busy/I/O
mapping, locked modes, malformed calendar values, delayed data connection, UTF-8
leaf bounds and listing cancellation/backpressure have host coverage. Use START,
confirm normal boot and remount SD afterward. This listing run preceded ASCII
file conversion; it is not evidence for FTP-ASCII-001. Ordered pipelining remains
unsupported.

## ASCII file transfers

FTP-ASCII-001 is **HARDWARE_PASS** on `2373ac09d50e` (2026-10-15), using direct
uploads. All six checks passed in 2.101 seconds; fixture hashes, byte totals and
SD cleanup were independently verified. Shutdown logged 31,086 bytes written
and synced, no errors and only the expected full-SD warning.
[Result](../tests/hardware/FTP-ASCII-001-result.json),
[log](../tests/hardware/FTP-ASCII-001-console.log).
Native staged-mode ASCII remains untested. Transmit ASCII subsequently passed
as TRANSMIT-ASCII-003 below. No repeat is requested. To reproduce, use the exact payload in the
[archived request](../tests/hardware/FTP-ASCII-001-request.md), press X, and run
with a fresh report path:

```sh
python3 tools/ftp_ascii_client.py --report local/ftp-ascii-001/result.json
```

The client prompts privately for credentials, creates one unique directory and
five disposable files totaling under 64 KiB. Six checks cover raw NVT upload and
binary readback, raw ASCII download, Python text-client operations, empty and
unterminated files, SIZE/REST refusals plus binary resume, and exact-path cleanup.
Only the fixtures are converted; existing files are untouched. The report records
stored and wire byte counts/hashes without network addresses or credentials.
On failure the test directory is retained. Use START, confirm normal boot and
remount SD after the test. Host tests cover both upload modes, delayed writes,
conversion across split receives, expansion/backpressure/ACK completion, errors,
cancellation and actual lwIP receive-window replenishment.

## Independent display and file log levels

LOG-LEVELS-001 is a focused **HARDWARE_PASS** on `b7166b1b6a07`: INFO display /
DEBUG file configuration, DEBUG startup/socket events and a complete automatic
exit snapshot are verified in the SD log. Two logins and 16 listings completed,
with no ERRORs and the expected full-root WARN. Operator reported completion;
screen/scroll behavior and cold/normal-boot steps were not separately captured.
[Result](../tests/hardware/LOG-LEVELS-001-result.json),
[log](../tests/hardware/LOG-LEVELS-001-console.log). No repeat is requested.
Use the [archived request](../tests/hardware/LOG-LEVELS-001-request.md) to reproduce
the artifact and deployment/rollback procedure. One short launch with
`log_level=info`, `log_display_level=info`, `log_file_level=debug`, `log_file=1`
checks INFO-only display activity and scrolling while a Transmit login/listing
produces additional DEBUG file records. START should add detailed DEBUG exit
counters to the file without putting them on the INFO display. No FTP writes,
AP outage or prolonged soak are needed. Manual L+R intentionally overrides both
thresholds and should not be used to assess ordinary filtering.

Host coverage checks every display/file threshold pair, the legacy fallback and
override order, invalid/duplicate settings, disabled/failed sinks, retained boot
replay, file-only records larger than both buffers, and native redraw/scroll
stability. Remove the two new override keys before rolling back to an older FIRM,
whose strict configuration parser does not recognize them.

## Transmit ASCII and five parallel transfers

TRANSMIT-ASCII-003 is **HARDWARE_PASS** on unchanged `2373ac09d50e` (2026-10-15).
The operator set `max_sessions=5`; Transmit 5.11.7 kept its five-transfer settings.
UI progress and console intervals show five overlapping uploads and downloads.
All five 2 MiB binary hashes and three text comparisons passed through Transmit
and direct SD readback. TYPE A was used for .txt and TYPE I for .bin; ASCII SIZE
550 did not prevent transfers. No 421/426/451 replies appeared. Aggregate batch
rates were 426.46/429.75 KiB/s upload/download, not per-file rates. Written and
synced shutdown totals both equal 10,495,185 bytes; no ERROR logs.

The agent did not change client settings. The operator completed the shutdown/
normal-boot/remount request; the unique `firmftp-transmit-2cb507a4dce7` folder is
retained on SD for evidence. No repeat or new deployment is requested.
[Result](../tests/hardware/TRANSMIT-ASCII-003-result.json),
[console log](../tests/hardware/TRANSMIT-ASCII-003-console.log),
[transcript excerpts](../tests/hardware/TRANSMIT-ASCII-003-transcript-excerpts.txt),
[procedure](../tests/hardware/TRANSMIT-ASCII-003-request.md).

## Saved system-network check

SYSTEM-NETWORK-001 has a scoped [hardware pass](../tests/hardware/SYSTEM-NETWORK-001-result.json):
one saved WPA2 profile, paired DHCP overriding retained INI static settings,
FTP browsing and a completed download. The
[archived request](../tests/hardware/SYSTEM-NETWORK-001-request.md) describes the
procedure; it is not a pending operator task. Host fixtures contain only synthetic
DISA/SAVE/CFG data. Multi-profile selection and additional combinations retain
the limits in [saved networks](SYSTEM-NETWORKS.md).
