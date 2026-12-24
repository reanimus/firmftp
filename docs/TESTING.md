# Build, deployment and testing

Use [release status](RELEASE.md) for supported configurations and coverage limits,
[current status](STATUS.md) for project navigation, and
[maintenance](MAINTENANCE.md) for remaining work. [TEST_REQUEST](../TEST_REQUEST.md)
contains only an active operator handoff, when needed.

## Reproducible build

Run from the repository root with Python 3.9 or newer:

```sh
git submodule update --init --recursive
make deps
make doctor
make test-host
make
make release
python3 tools/package.py --mode debug
python3 tools/package.py --mode release
```

Submodule initialization is the explicit network step. Ordinary builds prepare
and verify pinned sources/patches offline. The wrapper uses the installed
identity-checked `3dsfirmdev:latest` container when devkitARM is unavailable
locally; it never pulls a floating image. A direct container invocation is:

```sh
container run --rm -v "$(pwd):/app" -w /app 3dsfirmdev:latest make
```

The wrapper mounts at `/work`; this equivalent manual invocation mounts at
`/app`. Both run the same checkout. CI uses `ubuntu-26.04` for both jobs and a
separately digest-pinned public devkitPro image for native compilation. It builds
`firm_builder` and `dma330as` from our pinned submodules and adds their directories
to PATH; no helper installation or floating source fetch is needed. See
[the workflow](../.github/workflows/build.yml) and [dependencies](DEPENDENCIES.md).
Tool versions and helper hashes are recorded in each build manifest.

Each validation run executes host sanitizer/Python tests once on the Ubuntu runner with `HOST_CC=clang-21`,
then mounts the same checkout into the devkitPro container to build debug and
release sequentially. Both packages are checked with `tools/package.py`; it
requires the matching host-test stamp and verified native artifacts without
rebuilding or rerunning the suite. The base container's host GCC 12 cannot parse
the C23 `bool`/`alignas` used by native-adapter tests; its devkitARM cross-compiler
is a separate, newer compiler. Local host tests likewise need a C23-capable host
compiler (for example Clang 21), selected with `HOST_CC` when necessary.

Branch pushes and PRs use `build.yml`; version tags use `release.yml`, which
reuses a successful non-PR build of the same commit. A tag arriving during that
build waits rather than launching a second full pipeline. Expired/missing candidate
artifacts trigger one build dispatch; failed builds block publication. Candidate
checks include commit/version, exact inventory and checksums. See
[release automation](RELEASE.md#tagged-github-releases) for retry and permission rules.

Local macOS ARM64 checks and GitHub's Linux x64 checks need not use the same host
executables. The pinned public devkitPro image has both Linux ARM64 and x64
variants; running its ARM64 variant locally checks the native build recipe, not
the GitHub runner or x64 binaries. The existing `3dsfirmdev` wrapper remains an
offline local convenience with preinstalled helpers. Do not infer byte-identical
artifacts from matching compiler version strings across host architectures.
The pinned base image's Linux ARM64 variant has locally built and packaged both
FIRM variants using freshly built pinned helpers and a matching macOS host-test
stamp. Its devkitARM GCC 16.1.0 and Binutils 2.46 version strings match the custom
image. This checks native compilation, layout and packaging; it is not a hosted
Ubuntu x64 CI pass or a new hardware test.

Debug and release share intermediates: **build them sequentially**. Native checks
validate FIRM headers/hashes, entry points, load destinations, maps and memory
budgets. Current images contain ARM9 AHB, ARM11 AXI, ARM11 DSP and FCRAM constant
sections. `arm11.bin`, `arm11.dsp.bin` and `arm11.fcram.bin` are separate load images,
not a flattened binary across the address gaps. Verification checks read-only
DSP UI code, non-executable constants, the final DSP/AXI reserved pages, and both
disjoint FCRAM NOLOAD arenas. Current builds require the 125 MiB unified heap;
the fourth section contains embedded timezone/font data, protocol strings and
public TLS constants. Older two/three-section
bundles and earlier heap layouts remain valid for rollback.

After both builds, `python3 tools/memory_report.py` prints regional used/free
bytes in KiB, FIRM sizes and heap capacity. CI appends this table to its job summary.
The figures come from verified ELF segments/sections and include BSS, alignment
holes and DSP protection-page rounding. They are static budgets, not runtime
heap availability or measured stack peaks. Both manifests must describe the same
source inputs.

Host tests explicitly enable ASan stack-use-after-return detection on every host,
including Python-driven protocol helpers, rather than relying on platform defaults.
They use ASan/UBSan, production protocol code, actual lwIP flows,
FatFs RAM disks and native bindings with fake devices. They cannot establish
physical cache/SD/radio behavior. `make format` and `make check-format` use the
pinned formatter on owned C/C++; see [style](CODING_STYLE.md).

The host runner validates its command inventory before compilation. Every
`tests/host/**/test_*.c` file must appear in a build, and every compiled standalone
variant must have a later execution command. The FTP and stream adapters are
explicit Python-driven helpers; `lwip_platform.c` is shared support. Other C files
require an explicit role instead of being silently skipped. The validator checks
required sanitizers and frame pointers, duplicate targets and build-before-run ordering.

Use `python3 tools/test_host.py --list` to inspect the validated inventory without
preparing dependencies, compiling, running tests or changing verification stamps.
Add test recipes in `host_commands()` in `tools/test_host.py`; classify new helpers
in `tools/host_test_inventory.py`. Python tests remain discovered as `test_*.py`.
A successful `build/host/verified.json` records the C targets and invocation
variants as well as the source identity. Failed runs remove stale verification;
only a complete C and Python pass creates a new stamp. This inventory verifies
registration and execution, not the quality or completeness of test assertions.

`make package` and `make package-release` are build/test/package shortcuts.
The Python packaging commands above require matching verified inputs; stale
builds/tests are refused. Complete bundles include source, symbols/maps, notices,
dependency/tool identities, blank configuration, client/setup tools and current
guides. They exclude private firmware, keys, INIs, raw captures and local logs.
Bundles are immutable. Documentation can change after packaging; do not rewrite
an existing bundle or infer that old binaries include later source changes.

Each bundle has a generic artifact-scoped smoke request generated from canonical
manifests. Packaging does not replace the workspace `TEST_REQUEST.md`. Prepare a
focused request explicitly for new hardware work.

Before building a deployment candidate, refresh recognized historical payloads:

```sh
python3 tools/payload_history.py --bundles dist --history config/payload-history.json --write
```

This verifies local bundle FIRM size/hash/identity and rejects conflicts/symlinks.
Omit `--write` for inspection. History is a build input, so refresh it before
build/test/package. No SD contents are changed by this command.

## SD deployment

Use a backed-up card mounted at an explicit destination. The following macOS
example assumes the volume is named `Depth`; substitute its actual mount path.

```sh
python3 tools/prepare_sd.py --bundle dist/<build-id> --sd-root /Volumes/Depth --reuse-config --keep-old
```

Prepare the private [configuration](CONFIGURATION.md) first. [Firmware](FIRMWARE.md)
loads from NAND unless SD blobs override it. The helper preserves existing INI,
firmware, boot.firm and unrelated payloads, verifies copies and preserves the private INI. Current payloads always share
the whole SD, ignoring legacy `export_root` entries; older bundles retain their
original directory-validation rules. Without `--keep-old`, it prunes only recognized
payloads matching exact filename/size/hash in that bundle's history. Keep a
verified host bundle and compatible private INI for rollback.

New payloads and newly provisioned configuration/fixture files are written to
unique `.firmftp-copy-*.tmp` files beside their destinations, flushed/synced and
read back before publication. An exclusive rename publishes the final name
without replacing an existing file, including one appearing during deployment.
Identical installed files are accepted on retry; different contents and symlinks
remain untouched. Old recognized payloads are pruned only after every current
file passes final readback and publication metadata sync where supported.

A process interruption before publication leaves no partial final `.firm` file.
Retry the same command: it uses a fresh temporary name. An abruptly killed process
may leave staging files; later runs deliberately preserve these because a name
alone does not prove ownership. Ordinary error cleanup removes only the current
invocation's temporary inode. Partial final files left by older deployment tools
still require inspection; they are not automatically replaced.

Exclusive publication uses macOS `renamex_np(RENAME_EXCL)` or Linux
`renameat2(RENAME_NOREPLACE)`; Windows uses its non-replacing `os.rename` behavior.
An unavailable exclusive rename fails closed by default. macOS's FAT32 driver
can reject this operation. For an offline SD card that no other tool is modifying,
add `--checked-rename` to the checkout helper: only an unsupported-operation error
permits a fallback. It takes a nonblocking advisory lock, checks the destination
(including dangling symlinks), then uses ordinary rename. The persistent empty
`.firmftp-deploy.lock` file is never deleted; process exit releases the lock, so
an interruption does not leave a stale lock blocking retry. Nonempty/symlink lock
files are preserved and refused. This serializes cooperating helper invocations,
but cannot prevent an unrelated writer creating the destination between check and
rename. Do not edit or copy files to the card concurrently in this mode.

Directory sync is attempted on
POSIX hosts; filesystems reporting it unsupported still receive synced file data.
Host tests cover process interruption, short I/O, sync/readback/publication
failures, concurrent destination creation and retry without premature pruning.
macOS and Linux host-filesystem tests are not a power-loss guarantee for FAT/SD
hardware, and Windows publication has not been exercised here.

Eject normally before moving the SD card. A cold launch means full power-off,
then direct launch through Luma without HOME Menu; no battery removal is needed.
Check the displayed build ID. Server-tab Power off drains/syncs/unmounts and powers off. Never
remove mounted media or deliberately cut power during writes.

## Focused mixed-transfer regression

The runner creates a unique directory under the configured export root and runs
binary and ASCII integrity/cancellation clients concurrently. Close other clients;
allow at least as many configured sessions as workers. Match `--upload-mode` to
the private INI. Address/credentials are prompted locally; reports omit them.
Use the displayed build ID and a fresh report path:

```sh
python3 tools/reliability_client.py --seconds 0 --workers 2 --upload-mode direct --build-id <displayed-build-id> --report local/my-regression/result.json
```

Verify the displayed build and select Allow changes on the Connect tab when prompted. `--seconds 0` completes one
round; `60` runs complete rounds for at least a minute; `1800` requests a 30-minute
soak. Active fixtures stay below 16 MiB. Successful children remove only their
exact fixtures/empty directories; failures retain evidence. The parent/sentinel
remain for SD readback. Interrupted checks, unexpected replies and hash failures
return nonzero. Afterward choose Server > Power off, confirm normal boot, then remount for log
collection and deterministic retained-file verification.

Add `--recover` only when recovery is the question being tested. The runner waits
for operator readiness, opens a partial upload, then asks for a brief AP restart.
Observe actual loss/seeking and renewed FTP readiness; no prolonged outage is
required. With multiple APs, roaming without an observed loss is inconclusive.
The runner checks fresh login, stale-control invalidation, write relock and
retained data, then asks for X and repeats both integrity clients. A changed
address can make the old-control probe inconclusive even when fresh login succeeds;
record the distinction. No separate DHCP-address-change acceptance gate exists.

## Specialized clients

Run each tool with `--help` before a focused check. Most accept `--report` and
prompt for private connection details. Use a fresh ignored `local/` report path;
keep test files within the unique directory created by the tool.

| Tool | Use / preconditions |
| --- | --- |
| `tools/reliability_client.py` | Mixed integrity, cancellation/QUIT and optional operator-assisted recovery; direct or staged mode |
| `tools/ftp_interop_client.py` | Control syntax/aliases, literal LIST arguments, Telnet ABOR and QUIT during upload; unlock first |
| `tools/ftp_ascii_client.py` | NVT text conversion, binary readback, standard text-client operations, SIZE/REST representation rules; unlock first |
| `tools/file_management_client.py` | Create/move/delete, replacement, locks and interruption; start locked and follow unlock prompt |
| `tools/compatibility_client.py` | Resume, metadata/timestamps and UTF-8 path compatibility |
| `tools/compatibility_extras_client.py` | Additional protocol/metadata/lock edge cases |
| `tools/upload_resume_client.py` | Direct-mode interrupted-upload recovery across safe shutdown/reboot; use the successful prepare report with `--resume-from` |
| `tools/ftp_listing_client.py` | Literal LIST/NLST arguments, facts and permissions |
| `tools/ftp_read_client.py` | Read-only fixture workflow; prepare the matching manifest first |
| `tools/ftp_client.py` | Older comprehensive staged-upload/interruption checks; do not use its write workflow with direct mode |
| `tools/memory_client.py` | Separate finite in-memory TCP diagnostic; requires `mode=memory`, not FTP mode |
| `tools/throughput_client.py` | Upload, server-hash and download rates with SHA-256 verification; unlock first, or use `--remote-file` to read one existing file without writing |

FTP client entry points share hidden terminal prompts and exclusive report
creation. Use a new report path without symlinks: the file is reserved with private
permissions before credentials, unlock prompts or network operations. Completed
results and reliability checkpoints are flushed and synced. Interruption can
leave an empty or partial report; retain it and choose a new path for a retry.
Reports omit credentials and raw server/exception text. Each client retains its
own disposable-file, upload-mode and unlock/recovery rules. The shared helper is
included in standalone bundles.

### Throughput baseline

`tools/throughput_client.py` measures how fast the console moves data, so a
change to TCP windows, chunk sizes or the SD path can be compared with a
recorded baseline instead of an impression. Run it before and after such a
change with the same parameters, network position and card:

```sh
python3 tools/throughput_client.py --report local/throughput-baseline.json --label "staged, boost on"
```

By default it uploads one 8 MiB file of generated data three times, and for
each round reports three rates:

- **upload**: first byte sent until the 226 reply, so it includes the sync,
  close and publication. `sent_seconds` in the report is the network part.
- **hash**: the server's own `XSHA256` of that file. No file data crosses the
  network, so this isolates SD reads and the ARM9 round trip. It is paced to
  stay behind other work and is a lower bound on read speed, not a maximum.
- **download**: RETR until the 226 reply, with time to first byte recorded.

Every transfer is verified with SHA-256 and a mismatch fails the run. The
tool creates `firmftp-bench-<id>` at the SD root, deletes only its own files
and removes the directory; a failure names any leftover. `--mib`, `--rounds`
and `--streams` (up to four parallel connections) change the load, bounded to
64 MiB per file and 128 MiB per round. `--mode download --remote-file /path`
reads an existing file repeatedly and writes nothing, so it needs no unlock.
`--label` is stored in the report to tell runs apart. Reports keep every
sample plus the minimum, median and maximum; they omit the address and
credentials.

A transfer fails after 60 seconds without progress or when it falls below
8 KiB/s overall, so a slow console is measured rather than rejected. The tool
prints nothing until it finishes, and the run lasts as long as the rates
dictate: at 35 KiB/s the defaults take about half an hour. Use `--mib 2` when
a first run shows rates like that; it finishes in about seven minutes.

Rates describe one client, access point, distance and card. Wi-Fi conditions
vary between runs, so compare medians of several rounds and repeat a
surprising result before acting on it. The host suite runs the same tool
against the real FTP core over loopback; that checks the tool and protocol,
not radio or SD speed.

For the older staged client, prepare fresh SD/host fixtures before running. This
example uses the fixed full-SD export:

```sh
python3 tools/ftp_client.py prepare --sd-root /Volumes/Depth --export-root sd:/ --host-dir local/my-staged-test
python3 tools/ftp_client.py run --manifest local/my-staged-test/manifest.json --report local/my-staged-test/result.json
```

Start locked. This client checks refusals before prompting for X, then tests
empty/small/nonaligned/32 MiB round trips, concurrency, interruptions and malformed
input. `--readback-only` requires the manifest's uploaded fixtures to exist.
Optional `--capture local/my-staged-test/capture-001` bounds tcpdump output to two
64 MB files on macOS; only capture uses sudo. Captures contain plaintext secrets
and remain private. Keep the host network interface stable during a run.

Ordinary-client checks complement scripted checks. Transmit has scoped passes in
[support summary](RELEASE.md#supported-configurations). Use disposable files, compare
hashes, and record actual client/version/settings; restore any temporary settings.

## Logging and NAND checks

Log rotation can be tested with a small configured file limit and explicit manual diagnostics
snapshots. No card-fill test or automatic periodic diagnostic spam is needed.
Use a dedicated request stating the expected file count/size; the current handoff
may concern another subsystem. [Logging](LOGGING.md) defines filtering, retention,
ERROR sync and failure behavior.

For NAND firmware testing, move the complete SD override aside under a fresh name;
any remaining expected blob forces explicit-SD validation. Keep a restoration
record and verify hashes before/after. Leave keys unchanged unless specifically
testing key sourcing. Restore the override after collecting the log. See [firmware](FIRMWARE.md).

## Recording results

Keep completed requests, console logs, captures and client/build/deployment reports
under a fresh ignored `local/<test-name>/` directory. Do not add per-run records
to source control or package them as documentation. Use
[result-template.txt](../tests/hardware/result-template.txt) when useful. Private
logs can contain network addresses, filenames or stack secrets.

Record the exact bundle/build identity, tested behavior, failures and operator
observations. Source review, host tests, builds and physical-console tests are
different evidence. Do not infer cold-launch procedure or normal boot from a
client PASS alone. Summarize durable coverage changes in [support](RELEASE.md),
without copying a run chronology or claiming untested combinations.

An active `TEST_REQUEST.md` should identify the artifact, changed uncertainty,
permitted writes, steps, pass/failure conditions, safe shutdown and rollback.
Move the completed request to `local/` and reset the handoff when finished.


## Timezone build inputs

The first build/test run fetches pinned IANA archives over HTTPS, verifies their
SHA-256 hashes, and compiles the host `zic` tool with `make` and a C compiler.
`python3 tools/timezone_data.py` explicitly prepares the same cache. Further
builds verify and reuse it offline. The source database is not checked into Git.
The FIRM embeds deduplicated zoneinfo; deployment needs no separate timezone
files. Native layout checks cover the fourth load section and reduced heap. See [timezone data](TIMEZONES.md).

## Manual updater checks

Host tests cover version/manifest/FIRM validation, fragmented HTTP, verified TLS
and certificate failures, explicit consent, cancellation, IPC bounds and
per-step native storage failures. The TLS test helper uses loopback sockets and
OpenSSL-generated test certificates; it does not contact release servers.
Certificate and transport cases run under TLS 1.3 and TLS 1.2 against Python's
`ssl` server. The per-suite and per-group cases need a server pinned to one
choice, which that module cannot express, so they start `openssl s_server`
from the same command-line tool that makes the certificates.

Key-update cases use that server interactively: its `k` and `K` commands send
a TLS 1.3 KeyUpdate. Its output goes to a pseudo-terminal, because it
acknowledges those commands through buffered C stdio. `build/host/tls-key-update`
links the TLS library alone with the updater's configuration; after a real
handshake it plays the server itself for the cases a real one will not
produce. Downgrade cases need no extra tool: a small proxy rewrites the
client's hello on its way to Python's `ssl` server, and a bare socket answers
with hand-built hellos.

For hardware, use the exact active `TEST_REQUEST.md`. First check cold startup,
normal FTP service and the update dialog/loader path without installing. A real
replacement test requires a published newer stable release with a matching
manifest and a separately retained known-good payload for rollback. Do not
modify published manifests or version labels to simulate success. Verify the
updated file over FTP and cold-launch it, then confirm its displayed version.
The original filename intentionally remains unchanged. See [updates](UPDATES.md).
