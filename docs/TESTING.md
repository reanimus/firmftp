# Build, deployment and testing

Use [release status](RELEASE.md) for artifact identities and scoped hardware
coverage, [current status](STATUS.md) for the deployed build, and
[maintenance](MAINTENANCE.md) for remaining work. [TEST_REQUEST](../TEST_REQUEST.md)
is the most recent operator handoff; a completed request is not a repeat request.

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
`/app`. Both run the same checkout. CI uses a separately pinned public devkitPro
image and builds helper tools from pinned submodules; see
[the workflow](../.github/workflows/build.yml) and [dependencies](DEPENDENCIES.md).
Tool versions are recorded in each build manifest.

Debug and release share intermediates: **build them sequentially**. Native checks
validate FIRM headers/hashes, entry points, load destinations, maps and memory
budgets. Host tests use ASan/UBSan, production protocol code, actual lwIP flows,
FatFs RAM disks and native bindings with fake devices. They cannot establish
physical cache/SD/radio behavior. `make format` and `make check-format` use the
pinned formatter on owned C/C++; see [style](CODING_STYLE.md).

`make package` and `make package-release` are build/test/package shortcuts.
The Python packaging commands above require matching verified inputs; stale
builds/tests are refused. Complete bundles include source, symbols/maps, notices,
dependency/tool identities, blank configuration, client/setup tools and sanitized
evidence. They exclude private firmware, keys, INIs, raw captures and local logs.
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
firmware, boot.firm and unrelated payloads, provisions the configured export
directory, and verifies copies. Without `--keep-old`, it prunes only recognized
payloads matching exact filename/size/hash in that bundle's history. Keep a
verified host bundle and compatible private INI for rollback.

Eject normally before moving the SD card. A cold launch means full power-off,
then direct launch through Luma without HOME Menu; no battery removal is needed.
Check the displayed build ID. START drains/syncs/unmounts and powers off. Never
remove mounted media or deliberately cut power during writes.

## Focused mixed-transfer regression

The runner creates a unique directory under the configured export root and runs
binary and ASCII integrity/cancellation clients concurrently. Close other clients;
allow at least as many configured sessions as workers. Match `--upload-mode` to
the private INI. Address/credentials are prompted locally; reports omit them.
This example targets the tested release build and requires a fresh report path:

```sh
python3 tools/reliability_client.py --seconds 0 --workers 2 --upload-mode direct --build-id firmftp-release-ac6ba6670f88 --report local/my-regression/result.json
```

Verify the displayed build and press X when prompted. `--seconds 0` completes one
round; `60` runs complete rounds for at least a minute; `1800` requests a 30-minute
soak. Active fixtures stay below 16 MiB. Successful children remove only their
exact fixtures/empty directories; failures retain evidence. The parent/sentinel
remain for SD readback. Interrupted checks, unexpected replies and hash failures
return nonzero. Afterward use START, confirm normal boot, then remount for log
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

For the older staged client, prepare fresh SD/host fixtures before running. This
example assumes full-SD export; use the actual configured root:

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
the [evidence table](RELEASE.md#hardware-evidence). Use disposable files, compare
hashes, and record actual client/version/settings; restore any temporary settings.

## Logging and NAND checks

Log rotation can be tested with a small configured file limit and explicit L+R
snapshots. No card-fill test or automatic periodic diagnostic spam is needed.
Use a dedicated request stating the expected file count/size; the current handoff
may concern another subsystem. [Logging](LOGGING.md) defines filtering, retention,
ERROR sync and failure behavior.

For NAND firmware testing, move the complete SD override aside under a fresh name;
any remaining expected blob forces explicit-SD validation. Keep a restoration
record and verify hashes before/after. Leave keys unchanged unless specifically
testing key sourcing. Restore the override after collecting the log. See
[firmware](FIRMWARE.md) and the completed
[release/NAND request](../tests/hardware/REVIEW-RELEASE-001-request.md).

## Hardware evidence and support

The [release evidence table](RELEASE.md#hardware-evidence) owns the current
support summary. Latest checks are REVIEW-VALIDATION-001 (debug/recovery) and
REVIEW-RELEASE-001 (release/NAND). Earlier passes include the 30-minute mixed soak,
Transmit compatibility, static IPv4, full-SD export, file management, log rotation
and legacy Wi-Fi, each tied to its original binary. No universal model/AP claim or
throughput guarantee follows from those results.

Sanitized requests/results remain under [tests/hardware](../tests/hardware/).
The [archived testing narrative](history/TESTING-2026-10-20.md) retains detailed
per-feature outcomes and older client procedures. It is provenance, not an active
backlog. Original ten-launch accounting remains incomplete, but confirmed cold
launches exist for both current variants; no arbitrary repeat-count test is
currently requested. Future testing should answer a concrete change or risk.
