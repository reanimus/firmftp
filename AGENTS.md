# Agent guide — firmftp

firmftp is a standalone Nintendo 3DS FTP server, built as a `.firm` payload and
launched through an existing chainloader. It runs without Nintendo OS services.
The codebase already contains the radio, security, network, storage and FTP
implementation. Work from the current implementation; do not restart the original
proof-of-concept sequence or treat historical milestone gates as a task backlog.

## Start here

1. Inspect `git status` and the relevant diff before editing. Preserve unrelated
   user changes, pinned dependencies and existing artifacts.
2. Read [README.md](README.md) for setup and controls, and
   [docs/STATUS.md](docs/STATUS.md) for current evidence and known issues, and
   [docs/MAINTENANCE.md](docs/MAINTENANCE.md) for prioritized follow-up work. Use
   [docs/INDEX.md](docs/INDEX.md) to find the relevant subsystem guide.
3. Read the subsystem's public header, implementation and existing tests together.
   Check the native adapter as well as portable logic when ownership or timing is
   involved. Prefer a focused change over a cross-layer rewrite.
4. Implement and validate the requested behavior. Do not infer a feature request
   from a historical TODO, an old pending label or an optional capability.

Current guides describe supported behavior. Older Git revisions and local
requests explain experiments; their restrictions or pending results may be superseded. Resolve discrepancies against the code, latest
scoped evidence and the user's instructions. Record relevant decisions in the
current subsystem guide rather than accumulating a chronological diary here.

## Codebase map

| Area | Start with | Responsibility |
| --- | --- | --- |
| Application lifecycle/UI | `source/arm11/main.c` | Startup, configuration, connection attempts, status, controls and shutdown |
| Graphical interface | `source/ui/app_ui.c`, `source/ui/app_ui_internal.h`, `source/ui/app_ui_*.c` | Core owns screen/dialog lifetime and actions; private modules handle settings, editors, timezone navigation and widgets; `app_ui_log.c` owns the top viewer |
| Radio/session orchestration | `source/arm11/app_radio.c`, `include/app_radio.h` | Bootstrap, authentication handoff, serving/rescans and transient cleanup inside one live SDIO session; main owns quiesce/restart |
| Attempt lifecycle | `source/arm11/app_lifecycle.c`, `include/app_lifecycle.h` | Attempt timing/history, completed totals, owner-drain checks and retry bookkeeping; main executes hardware actions |
| Application network configuration | `source/arm11/app_network.c`, `include/app_network.h` | Private settings/cache/material owner, credential preparation and persistent scan plans; main retains configuration IPC and storage gates |
| Application diagnostics | `source/arm11/app_diagnostics.c`, `include/app_diagnostics.h` | Borrowed counter view and subsystem snapshot formatting; ownership stays in main |
| Platform/runtime | `source/platform.c`, `source/platform_panic.c`, `include/platform*.h` | Monotonic time, bounded hardware waits, IPC service and exception cleanup |
| IPC wire contract/dispatch | `include/ipc_arguments.h`, `source/arm9/ipc_dispatch.c`, `source/arm9/ipc_validate.c` | Word-array layout helpers, validated application-context dispatch and cache handoff; donor PXI retains serialization |
| ARM9 filesystem owner | `source/arm9/filesystem.c`, `source/arm9/main.c`, `libraries/libn3ds/include/fs.h` | Application-context FatFs handles, ancestor locks, metadata and publication policy; the platform patch retains disk I/O/configuration |
| Synchronous filesystem IPC | `source/arm11/filesystem_ipc.c`, `include/ipc_arguments.h` | Donor-compatible configuration/root-validation calls; callers serialize with asynchronous FTP/log jobs |
| SDIO | `source/sdio/sdio.c`, `source/arm11/sdio_native.c`, `include/sdio*.h` | Portable controller logic, native register access, enumeration and transfers |
| Radio bootstrap/transport | `source/radio/`, `source/arm11/radio_firmware.c`, `include/radio.h` | Validated firmware profile, BMI/HTC/WMI, credits and scanning |
| Wi-Fi security/session | `source/security/`, `include/wifi_*.h` | Credentials, on-device entropy, supplicant actions, association and service polling |
| Supplicant integration | `source/wpa_port/`, `source/wpa_upstream/`, `include/ff_wpa_*.h` | Bounded native OS/crypto adapters and upstream compilation wrappers |
| IP/recovery/diagnostics | `source/network/`, `include/net_ip.h`, `include/recovery.h` | lwIP integration, frame conversion, retry decisions and memory TCP diagnostic |
| FTP state machine | `source/ftp/ftp.c`, `include/ftp.h` | Control parsing, session/transfer state, authorization and storage jobs |
| FTP network/storage adapters | `source/ftp/ftp_lwip.c`, `source/arm11/ftp_storage.c` | Raw TCP callbacks, passive connections, serialized ARM9 storage and root validation |
| Paths/configuration/time | `source/ftp/ftp_config.c`, `source/firmftp_config.c`, `source/ftp/ftp_time.c`, `source/arm*/clock_native.c` | Path rules, unified INI, FAT/UTC conversion and native RTC reads |
| Logging | `source/event_log.c`, `source/service_log.c`, `source/arm11/log_native.c` | Scrollback ring, file queue/rotation, event severity and native display/storage |
| Build/layout | `Makefile`, `arm9/`, `arm11/`, `tools/build.py`, `tools/verify_firm.py` | CPU builds, linker layout, input identity and FIRM validation |
| Host tests | `tests/host/`, `tools/test_host.py` | Sanitizers, fake devices/filesystems, actual protocol core and tool tests |
| Hardware tooling | `tools/prepare_sd.py`, `tools/reliability_client.py`, other `tools/*client.py` | Verified deployment and scoped client checks; use each tool's `--help` |
| Public configuration | `config/firmftp.ini`, `tools/firmftp_config.py` | Public defaults template and host-side validation/provisioning |
| Dependency preparation | `upstream/`, `libraries/dependencies.json`, `tools/dependencies.py`, `patches/` | Pinned submodules, selected sources and reproducible local patches |

`include/` holds cross-layer contracts. `tests/host/ftp_posix.c` adapts the actual
FTP core for host protocol tests; do not substitute a separate test server.
`source/legacy_config.c`, `config/legacy/` and some historical filenames exist for
compatibility. Preserve serialized schemas and protocol magic when renaming code.

## Current behavior to preserve

See [configuration](docs/CONFIGURATION.md), [FTP](docs/FTP.md),
[logging](docs/LOGGING.md) and [architecture](docs/ARCHITECTURE.md) for details.
These describe the current product, not a prohibition on requested extensions.

- Wi-Fi supports explicit WPA/WPA2-Personal AES/TKIP and static WEP on 2.4 GHz,
  with DHCP or static IPv4 and passive FTP. Hardware coverage differs by mode;
  consult docs/RELEASE.md. WPA negotiation uses upstream wpa_supplicant; do not replace it with
  handwritten handshake or cryptographic algorithms or silently downgrade modes.
- Normal service and reconnect have no total lifetime cap. Startup AP absence and
  network loss both retry until recovery or local cancellation. Individual
  operations retain deadlines. Unsafe teardown and unsupported hardware/firmware
  stop visibly rather than retrying speculative operations.
- The optional runtime INI is `sd:/3ds/firmftp/firmftp.ini`. An absent file uses
  public root/alpine credentials, protected writes, and saved NAND networks.
  Existing malformed/unreadable files still fail; local Save creates a missing INI.
  Defaults agree with the public template. Keep native parsing, host validation, examples and tests in
  agreement when adding a setting; preserve intentional legacy aliases.
- FTP supports configurable parallel sessions, binary/ASCII transfers, resume,
  metadata/listings and file management. Each session has one outstanding
  operation; general ordered command pipelining is not promised. Preserve the
  documented ABOR/QUIT behavior and advertise only implemented features.
- FTP always shares `sd:/`. Obsolete `export_root` entries are ignored and GUI
  saving removes them. Every operation uses shared path validation and native
  FAT alias checks; no other volume is exposed.
- `write_protect=1` requires local per-boot unlock; recovery relocks writes.
  With protection off, authenticated writes are always allowed. Legacy
  `allow_writes` is a fallback only when the new policy is absent.
  Protect files blocks new mutations; accepted operations retain authorization
  through completion/cleanup. Saving protection/upload mode applies immediately;
  accepted uploads retain their starting mode. Changing protection on relocks;
  unrelated saves preserve local unlock. Endpoint/session/name changes restart
  only FTP after local confirmation while serving, draining accepted storage first.
  X has no unlock action.
  Replacement is supported. Staged uploads remain the default; direct uploads
  deliberately retain partial destination files for resume across reconnect or
  reboot. Respect the selected mode rather than enforcing the old no-overwrite
  or temporary-only policy. Keep file/ancestor locking and failure semantics.
- Server-tab Power off confirms unsaved settings (Save and power off / Discard / Cancel), then drains work and powers off; START accepts keyboard entries and otherwise has no UI action; “Allow changes” unlocks configured writes; L/R switch tabs,
  D-pad navigates controls. In keyboard editors B backspaces and SELECT cancels;
  elsewhere B closes dialogs. Diagnostics is a debounced UI
  action; there is no separate Stop action or L+R shortcut. Top-screen logs remain usable
  with file logging disabled. Display/file thresholds are independent, with
  `log_level` as their fallback. Exit diagnostics respect filters.
- Treat raw RTC time as UTC and use the selected IANA timezone (or legacy fixed offset) for local FAT timestamps.
  Wall-clock adjustments must not affect monotonic network/hardware deadlines.

## Ownership and correctness rules

Read [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) before changing execution context,
memory placement, IPC, queues or cleanup.

- One ARM11 application core owns networking, FTP and UI. lwIP uses `NO_SYS=1`
  and the raw API, not sockets/netconn. Keep protocol work out of IRQ context;
  handlers acknowledge/capture bounded work and return.
- ARM9 owns SD/FatFs. Only one filesystem IPC command is outstanding at a time.
  Keep accepted jobs and their buffers alive until completion, even after socket
  loss or cancellation. Do not recursively poll FTP/storage from callbacks.
- Shared IPC outputs use explicit cache maintenance and separate cache lines from
  private state. Preserve alignment, buffer lifetime, barriers and linker guards;
  `volatile` does not provide coherence. Do not introduce DMA or move regions
  without reviewing the corresponding ownership and map checks.
- Distinguish received, queued, transmitted, TCP-acknowledged, filesystem-written
  and synchronized bytes. A queued send or successful write is not durable upload
  completion. Check short I/O, sync, close and publication results before success.
- Keep allocations, queues, parser lengths and arithmetic bounded. Validate wire
  lengths before copying and decode endianness explicitly. Unwind owned resources
  on failures; never return success from an unimplemented/error path.
- Every hardware wait needs an independent timer, a deadline, cancellation where
  feasible and useful failure evidence. Do not rely on the awaited IRQ to wake a
  timeout check. Intentional idle/panic loops are different from hardware waits.
- Reconnect closes old sessions/listeners, invalidates IP/key state and drains
  storage before reusing owners. Rescan recoverable network failures; restart the
  radio only through the documented clean teardown path when required.
- Logging runs in application context. Keep display eviction independent of file
  output, preserve wrapped-row scrolling, and avoid routine developer-detail
  floods at INFO. Follow [log levels](docs/LOGGING.md) and update the
  [message audit](docs/LOG-MESSAGE-AUDIT.md) when changing emitted messages.
- Use pinned primary sources for register values, access widths, acknowledgment
  semantics, firmware ranges and protocol layouts. Preserve calibration and
  regulatory limits. Unknown chip/profile combinations fail before uploads or
  speculative writes. Keep facts and hardware hypotheses distinct.

## Editing conventions and dependencies

Follow [docs/CODING_STYLE.md](docs/CODING_STYLE.md) for project-owned C/C++.
Use descriptive names, units where useful, explicit braces and API comments about
ownership, progress and errors. Preserve compiler language standards and include
order where significant. The OpenTitan-derived style does **not** apply to Python;
follow each Python module's existing conventions.

Use `make format` and `make check-format` with the pinned clang-format version.
The helper selects owned C/C++ and excludes imported helpers, upstream wrappers
and generated vectors. Do not run a recursive formatter over dependency trees.

Dependencies are pinned submodules under `upstream/`. Selected library trees under
`libraries/` are ignored, generated and hash-verified. Never fix a dependency by
leaving edits only in either location. Keep local modifications in the checked-in
patches and update their recipe hashes; see
[docs/DEPENDENCIES.md](docs/DEPENDENCIES.md). Preserve upstream notices/licenses.
Normal builds must not fetch floating revisions or install system packages.

## Build and validation workflow

Run from the repository root. Python tooling requires Python 3.9 or newer.

| Command | Use |
| --- | --- |
| `git submodule update --init --recursive` | Explicit network initialization for a fresh checkout |
| `make deps` | Prepare and verify selected dependency sources offline |
| `make doctor` | Report/check toolchain requirements and versions |
| `make format` / `make check-format` | Apply/check owned C/C++ formatting |
| `make test-host` | Run C sanitizer and Python unit/integration tests |
| `make` | Build and validate debug FIRM plus symbols/maps |
| `make release` | Build and validate release variant |
| `make package` / `make package-release` | Build, test and create the corresponding immutable bundle |
| `python3 tools/dependencies.py --verify-source` | Reconstruct selected files from pinned upstream sources and patches |

The build wrapper uses devkitARM or the existing, identity-checked
`3dsfirmdev:latest` container. It does not implicitly pull an image. Native builds
must run sequentially because debug and release share intermediates. The direct
container invocation is `container run --rm -v "$(pwd):/app" -w /app 3dsfirmdev:latest make`.
IANA timezone inputs are fetched on first build/test use with pinned checksums
(`config/tzdb.json`); verified generated files stay under ignored `build/`.
Host integration tests open local loopback sockets. See
[docs/TESTING.md](docs/TESTING.md) for tools and platform details.

Choose validation appropriate to the change:

- For portable logic, add/regress meaningful tests of actual production code,
  including malformed inputs and relevant short-write/sync/cancellation failures.
  Run the full host suite for cross-layer changes.
- For native code, headers, dependency patches or memory/layout changes, build the
  affected variants and retain FIRM/ELF/map validation. Debug and release differ
  in optimization/checks; do not infer one build's result from the other.
- For docs-only changes, check referenced paths/commands and `git diff --check`;
  a hardware run or full native rebuild is not needed just to edit prose.
- Do not report host mocks, compilation or upstream claims as hardware passes.
  State any unrun checks and remaining uncertainty explicitly.

Build inputs include tooling, configuration and `AGENTS.md`, not only native
source. Editing those can invalidate build/test identities even without changing
runtime behavior. Packaging refuses stale or mismatched artifacts. Rebuild/retest
when making a new bundle; do not relabel an existing binary or rewrite an immutable
`dist/` bundle. Already verified matching builds can be packaged with
`python3 tools/package.py --mode debug` or `--mode release`.

## Hardware work, private inputs and deployment

The user operates the console. Do not assume UART/JTAG or console automation.
The documented setup is a 3DS XL, Luma3DS 13.4 and TP-Link Omada EAP660 access
points; consult current evidence before claiming any other model/profile works.
Reuse known environment details instead of repeatedly asking for them.

- Keep credentials, keys, firmware dumps, raw logs containing private information
  and packet captures out of Git, public reports and source/release bundles.
  Use ignored `local/` paths for private working data. Never log PASS arguments or
  key material. Stack dumps and FTP packet traces can contain secrets.
- Firmware comes from the user's console: explicit SD blobs override the private
  read-only NAND NWM loader. Key files stay on SD; no NAND volume enters FTP.
  Use [docs/FIRMWARE.md](docs/FIRMWARE.md) and `tools/firmware.py`; never obtain
  redistributed firmware packs or embed private blobs in the build.
- Deployment must use an explicit mounted destination and a verified bundle via
  `tools/prepare_sd.py`. Preserve private configuration with `--reuse-config`;
  use `--keep-old` when retaining a rollback payload. Pruning is limited to the
  helper's verified project-payload history, not filename guesses or broad globs.
- Never replace another payload or change bootloader settings, write NAND/FIRM partitions,
  OTP/fuses or radio EEPROM/calibration, or format/repartition media as part of
  development/deployment. The manual updater may replace its verified loader-provided
  SD path only after local confirmation, or explicitly offer the fixed Luma
  fallback when that path is invalid or missing; see [updates](docs/UPDATES.md).
  Do not expose other volumes or a remote execution path.
- Use disposable, bounded test files in a unique test directory on backed-up/spare
  media. Cleanup removes only owned test files and empty owned directories. No
  recursive/card-wide deletion, fill tests or deliberate power loss during writes.
  Exercise storage failures on host fakes first. Eject media normally.
- FTP is a trusted-LAN service with plaintext credentials/data. Do not enable
  Internet forwarding, UPnP or a remote shell as a setup convenience.

Request a focused hardware check only after its artifact compiles and packages.
Prepare `TEST_REQUEST.md` for that exact artifact, with test ID/question, source
revision/digest, build ID, FIRM filename/size/hash, relevant dependency/profile
identity, changes, SD paths, permitted writes, numbered steps, pass/failure
conditions, safe shutdown/rollback and requested observations. Keep examples free
of secrets. Hardware tooling must match the configured upload mode.

Minimize operator effort: test the changed uncertainty rather than repeating an
entire historical acceptance sequence. A cold launch means full power-off, direct
chainload without HOME Menu; a generic "done" is not a repetition count or proof of
normal boot. Preserve observations at their actual scope. Do not require lengthy
AP outages for an unrelated change, or treat unavailable hardware as a reason to
stop independent host work.

## Documentation and completion

Keep evolving information in the appropriate place:

- `docs/STATUS.md`: concise project state and navigation; keep build IDs and run
  chronology in local records.
- `docs/ARCHITECTURE.md`: ownership, memory and cross-layer decisions.
- Subsystem guides: configuration/protocol/logging behavior and operational limits.
- `docs/REFERENCES.md` and dependency inventories: source provenance and licenses.
- `docs/TESTING.md`: reusable build/deploy/test procedures. `TEST_REQUEST.md` holds
  only an active handoff. Keep completed requests, logs and per-run validation
  records under ignored `local/`, not in Git or release documentation. Summarize
  durable support limits in `docs/RELEASE.md`.

Use `SOURCE_REVIEWED`, `HOST_TESTED`, `BUILD_VERIFIED`, `HARDWARE_PENDING`,
`HARDWARE_PASS` and `HARDWARE_FAIL` accurately. Historical milestone IDs remain
valid evidence identifiers; new code, variables and tools should be named by
purpose. Git history preserves the original project plan.

Finish with what changed, relevant checks and their outcomes, any artifact made,
and concrete remaining work or uncertainty. Do not claim deployment, publication,
commit or hardware success unless it actually happened.
