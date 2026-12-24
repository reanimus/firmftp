# Agent guide — firmftp

firmftp is a standalone Nintendo 3DS FTP server launched as a `.firm` payload
through Luma3DS or another compatible chainloader. It runs without Nintendo OS
services. Networking, file management, a two-screen LVGL interface, persistent
settings, NAND configuration loading, NTP and manual HTTPS updates are implemented.
Work from this product, not the original milestone/proof-of-concept plan.

## Orient before editing

1. Run `git status --short` and inspect the relevant diff. Preserve unrelated
   changes, pinned dependencies and existing artifacts. Check recent commits if
   the task depends on what was just shipped. The compiled version is in
   `include/release_version.h`; do not infer it from an old build directory.
2. Read [README.md](README.md) for current setup and controls. Use
   [docs/INDEX.md](docs/INDEX.md) to find the subsystem guide, then read its public
   header, implementation, native adapter and tests together.
3. Consult [docs/STATUS.md](docs/STATUS.md), [docs/RELEASE.md](docs/RELEASE.md) and
   [docs/MAINTENANCE.md](docs/MAINTENANCE.md) for scoped evidence and optional work.
   A historical `HARDWARE_PENDING` label is not a missing implementation or an
   instruction to repeat an entire test campaign. Resolve inconsistencies against
   current code and the latest scoped user observations; update the relevant guide.
4. Implement the requested behavior, validate it, and report the result. Do not
   infer deployment, publication, hardware tests or unrelated features from a TODO.

`source/`, `include/`, `tests/`, `tools/`, `config/`, `assets/`, `patches/` and
`docs/` contain maintained project inputs. `build/`, `dist/`, generated library
copies and private `local/` records are not substitutes for source. Search within
this repository first; do not scan the user's entire home directory. Local donor
checkouts may exist under `~/Developer/` (for example `Luma3DS`); inspect their
revision and relevant files without modifying them or assuming they match a pin.

## Current product contracts

These are existing behavior to preserve, not restrictions against requested extensions.

- **Startup:** `sd:/3ds/firmftp/firmftp.ini` is optional. An absent file uses NAND
  firmware and saved networks, `firmftp.local:21`, public `root` / `alpine`
  credentials and protected writes. Existing malformed/unreadable files fail
  visibly. Settings Save creates a missing file. Public defaults are in
  `config/firmftp.ini` and `config/firmftp.ini.defaults`; the latter is a reference,
  not a runtime file to copy wholesale.
- **NAND first:** explicit SD firmware overrides NAND extraction. An explicit INI
  SSID bypasses saved network loading; otherwise INI IP settings are ignored and
  each saved profile supplies its own DHCP/static configuration. Saved profiles
  prefer unfailed WPA2 → WPA → WEP → Open, then signal and stable record order.
  Failed profiles rotate least-recently-failed first so each can be retried.
  Hidden profiles and fallback are implemented. Three system slots can yield up
  to six decoded records; do not equate record count with slot count.
- **Networking:** 2.4 GHz WPA/WPA2-Personal AES/TKIP, static WEP, saved open networks,
  DHCP/static IPv4 and mDNS are supported. wpa_supplicant owns WPA negotiation;
  do not substitute handwritten handshakes or silently downgrade security.
  AP absence/loss retries indefinitely until recovery or local shutdown;
  individual operations retain deadlines. Unsafe teardown stops visibly.
- **FTP:** passive FTP, 1–32 sessions, binary/ASCII, resume, append, UTF-8 names,
  timestamps/MLST/MLSD, server-side SHA-256 (HASH/XSHA256) and full file
  management. One outstanding operation per
  session; general ordered pipelining is not promised. Keep ABOR/QUIT semantics.
  A hash yields the shared SD slot between reads; keep it behind other work.
  FTP always exposes `sd:/`; obsolete `export_root` is ignored and removed on Save.
  Keep native FAT alias/path checks and file/ancestor locks.
- **Writes:** `write_protect=1` requires local Allow changes; Protect files relocks,
  and network recovery relocks. With protection off, authenticated writes are
  allowed. Legacy `allow_writes` is only a fallback. Accepted mutations keep their
  authorization through completion. Staged uploads are the default; direct mode
  deliberately retains partial destination files for resume, including after reboot.
- **Battery:** `low_battery_lock` and `critical_battery_drain` default on and act
  on the MCU low-battery interrupt while discharging. The 5% alarm refuses new
  FTP mutations until charging (then protection still needs Allow changes); the
  0% alarm takes the POWER_HELD emergency path. Policy is `source/battery_guard.c`.
  Only the interrupt may power off; never act on a polled level alone.
- **Settings:** brightness, display/file log levels and the log theme preview
  immediately.
  Save persists edits; credentials apply to new logins. Protection/upload-mode
  changes apply live, with accepted uploads retaining their starting mode.
  Enabling protection relocks; unrelated saves preserve the local unlock.
  Endpoint/session/mDNS changes restart only FTP after confirmation where needed,
  draining accepted storage and warning about affected clients. Timezone, scrollback and SD logging changes apply
  on Save. Drain queued file output before closing and switch rotation limits
  only between rotation chains. Network credentials are not GUI
  settings. See [configuration](docs/CONFIGURATION.md) for validation and aliases.
- **Time:** raw RTC is UTC. Server → Sync time is a manual NTP request to the
  service chosen in its dialog (Cloudflare or the NTP Pool; `net_time.c`).
  Embedded, checksum-pinned IANA TZif supplies local display/FAT time and DST;
  a legacy fixed offset remains supported. Timezone selection offers map/search,
  zoom/pan and the complete region/city list. Search matches IANA names, not every
  city; map points are representative locations, not zone boundaries. Wall-clock
  changes never affect monotonic deadlines.
- **Logs:** top-screen scrollback and file output have independent thresholds;
  `log_level` is their fallback. The bounded byte ring evicts whole entries and
  preserves wrapped-row scrolling; file output receives full entries even when
  display retention truncates them. File logging is optional. ERROR forces flush/
  sync; exit diagnostics respect levels. Avoid routine developer detail at INFO.
  On screen each row takes its entry's level color and the `[I]`-style tag is
  left out; `log_theme` picks the palette for the whole top screen. Files keep
  the tag, also for replayed early entries, and are never colored.

## Code navigation

| Task | Entry points and ownership |
| --- | --- |
| Main loop / connection attempts | `source/arm11/main.c`; `app_lifecycle.c`, `app_radio.c`, `app_network.c`, `app_diagnostics.c` in the same directory and their `include/` headers |
| UI lifetime / actions | `include/app_ui.h`, `source/ui/app_ui.c`, `source/ui/app_ui_internal.h`; private `app_ui_*.c` modules for settings, transfers, detail dialogs (login, server, update, time), shutdown, FTP restart, widgets and logs |
| Text editing / timezone picker | `source/ui/app_ui_keyboard.c`, `source/ui/app_ui_zone_map.c`, `source/ui/app_ui_timezone.c`; `assets/timezone-world.svg`, `tools/timezone_data.py` |
| Settings persistence / brightness | `include/settings.h`, `source/settings.c`, `source/arm11/settings_native.c`, `source/arm9/settings_store.c`; `source/brightness.c` and CPU-specific brightness adapter |
| Status, RTC, NTP, timezone | `source/arm11/ui_status_native.c`, CPU-specific `clock_native.c`, `source/network/net_time.c`, `source/timezone.c`, `source/ftp/ftp_time.c` |
| Battery protection | `include/battery_guard.h`, `source/battery_guard.c`, alarm sampling in `source/arm11/ui_status_native.c`, `battery_controls` in `source/arm11/main.c`, lock in `source/arm11/ftp_storage.c`; [configuration](docs/CONFIGURATION.md#battery-protection) |
| Manual updater | `include/update.h`, `source/update.c`, `source/update_http.c`, `source/arm11/app_update.c`, `source/network/net_https.c`, `source/arm9/update_store.c` |
| Config / NAND inputs | `source/firmftp_config.c`, `source/arm11/app_network.c`, `source/arm9/nwm_native.c`, `source/security/saved_networks.c`; [firmware](docs/FIRMWARE.md), [saved networks](docs/SYSTEM-NETWORKS.md) |
| FTP protocol / adapters | `source/ftp/ftp.c`, `include/ftp.h`, `source/ftp/ftp_lwip.c`, `source/arm11/ftp_storage.c`; [FTP](docs/FTP.md) |
| Filesystem / IPC | `source/arm9/filesystem.c`, `source/arm9/ipc_dispatch.c`, `source/arm9/ipc_validate.c`, `source/arm11/filesystem_ipc.c`, `include/ipc_arguments.h` |
| Radio / SDIO | `source/radio/`, `source/sdio/`, `source/arm11/sdio_native.c`, `source/arm11/radio_firmware.c`; `include/radio.h`, `include/sdio.h` |
| Security / crypto | `source/security/`, `source/wpa_port/`, `source/wpa_upstream/`, `source/digest.c`, `source/crypto_entropy.c`; [supplicant](docs/WPA-SUPPLICANT.md), [crypto](docs/CRYPTO.md) |
| IP / recovery | `source/network/`, `include/net_ip.h`, `include/recovery.h`; lwIP raw API, no sockets/netconn |
| Logging | `source/event_log.c`, `source/service_log.c`, `source/arm11/log_native.c`, `source/ui/app_ui_log.c`; [logging](docs/LOGGING.md), [message audit](docs/LOG-MESSAGE-AUDIT.md) |
| Runtime / memory | `source/platform.c`, `source/platform_panic.c`, `arm11/arm11.ld`, `arm9/arm9.ld`, `patches/`; [architecture](docs/ARCHITECTURE.md) |
| Builds / dependencies | `tools/build.py`, `tools/verify_firm.py`, `tools/memory_report.py`, `arm11/lvgl.mk`, `libraries/dependencies.json`, `tools/dependencies.py` |
| Packaging / releases | `tools/package.py`, `tools/update_manifest.py`, `tools/ci_release.py`, `.github/workflows/`, `include/release_version.h`, `docs/RELEASE-NOTES.md` |
| Tests / deployment | `tests/host/`, `tools/test_host.py`, `tools/host_test_inventory.py`, `tools/prepare_sd.py`, `tools/*client.py`; [testing](docs/TESTING.md) |

## UI work

Read [docs/INTERFACE.md](docs/INTERFACE.md) before changing navigation or rendering.
Both screens use LVGL. Bottom tabs are Connect, Transfers, Server and Settings;
Settings contains General, FTP, Files and Logs. Prefer existing LVGL widgets and
shared styling over parallel hand-rolled controls.

- L/R switches tabs; D-pad navigates controls and repeats held movement; A activates.
  SELECT switches log focus outside editors. In keyboard editors START accepts,
  B backspaces at the cursor, SELECT cancels. Elsewhere B closes dialogs and START
  has no action. Power off and Diagnostics are UI actions; no X unlock, B stop,
  START shutdown or L+R diagnostic shortcut. There is no separate Stop server.
- POWER_PRESS opens a confirmation even when idle. Recheck active transfers
  before normal shutdown. POWER_HELD signals an impending hardware cutoff.
  Prioritize storage cleanup without waiting for confirmation or dumping diagnostics.
- HOME saves a two-screen PNG. Preserve per-shot confirmation for password
  views, the password editor and the private QR, and consume wake presses.
  See [screenshots](docs/INTERFACE.md#screenshots).
- Server → Power off confirms unsaved edits, then drains work and shuts down.
  SD removal is terminal. Preserve the ARM9 removal latch, radio teardown
  and power-off-only warning. Never flush stale handles to reinserted media.
  Login details initially shows the username, with explicit password reveal.
  The address QR omits credentials. The private QR needs a separate action
  after reveal and shares its expiry. Confirm disconnect by session ID and slot.
  Password editors start blank and masked; never prefill or log the current secret.
- Login details, Server details, Software update and Sync time are tile
  dialogs in `app_ui_details.c`: fixed cards that never scroll, with Server
  details split into Status/Network/About pages. A new value must fit a tile at
  some font size; the host test checks every label stays inside its tile. The
  update dialog deliberately omits the install path.
- The QWERTY editor uses `lv_keyboard`/buttonmatrix maps plus `lv_textarea`;
  numbers/symbols have a separate page and numeric settings have their own maps.
  Preserve validation, cursor behavior, touch hit testing and controller navigation.
- UI receives copied snapshots/actions, not socket/config ownership. Rendering and
  flush callbacks must not perform hardware/filesystem I/O, recursively poll owners
  or reenter LVGL. Keep widget trees shallow and defer rebuilds as existing code
  does; nested layout/callback work previously exhausted the application stack.
- Header telemetry is cached: battery level polls, charger transitions use MCU
  events, Wi-Fi uses measured signal, and SD space scanning is incremental.
- Exercise `tests/host/test_app_ui.c` with the actual LVGL sources. Its preview modes
  render screenshots (for example `keyboard`, `timezone-map`, `timezone-zoom`);
  inspect the current CLI before use. Show rendered images rather than only paths.
  Host screenshots are not hardware responsiveness evidence.

## Ownership and memory rules

Read [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) before changing execution context,
allocation, IPC, queues, layout or cleanup.

- One ARM11 application core owns networking, FTP and UI (`NO_SYS=1`). IRQs capture/
  acknowledge bounded events; protocol work stays in application context.
- ARM9 owns SD/FatFs. Only one filesystem IPC request is outstanding. Keep accepted
  jobs and buffers alive through completion even after socket loss/cancellation;
  never recursively poll FTP/storage from callbacks. Preserve cache-line ownership,
  alignment, maintenance and barriers. `volatile` is not cache coherence.
- Distinguish queued, transmitted, TCP-acknowledged, written and synchronized bytes.
  Check short I/O, sync, close and publication before reporting upload success.
- Bound allocations, queues, lengths and arithmetic; decode wire endian explicitly.
  Unwind owned resources on failures. Every hardware wait needs an independent
  deadline and cancellation where feasible, not only the IRQ it is waiting for.
- Recovery drains old storage, closes sessions/listeners and invalidates IP/keys
  before reuse. Keep persistent owners across rescans; full radio restart follows
  the documented clean teardown path. Do not reintroduce withdrawn radio commands
  or reopen closed investigations without evidence.
- ARM11 uses the unified newlib FCRAM heap (122 MiB, `0x20200000–0x27C00000`).
  On retail New models, `source/arm11/new3ds.c` selects 804 MHz and enables
  PL310 before MMU setup. The saved `new3ds_boost` preference applies after
  configuration loads and on Save. Keep the LGR2 mapping and monotonic
  timer intact across changes. Keep IPC and DMA buffers outer non-cacheable. The
  extra 128 MiB is outside newlib and ARM9 IPC. See ARCHITECTURE before
  considering a runtime allocator that pools the disjoint ranges.
  The first 2 MiB are the fixed workspace;
  `0x27C00000–0x27E00000` holds page-separated executable code and read-only assets.
  The guarded 64 KiB application stack is `0x27E01000–0x27E11000`; bootstrap and
  other-core stacks are separate. DSP/AXI also retain loaded code/data. Consult
  the linker scripts and MMU patches, not an assumption that all code lives in AXI.
- LVGL/ThorVG/UI code and fonts/TZif/map assets use the FCRAM image. Preserve RX
  versus R/XN mappings, heap/stack guards, startup ordering and ELF/FIRM checks.
  `arm11/lvgl.mk` selects C/C++ sources and preserves object identity for placement.
  Large TLS/UI/parser scratch belongs in bounded owned heap storage, not on stack.
- Use pinned primary references for registers, widths, firmware layouts and limits.
  Preserve calibration/regulatory data. Unknown hardware/profile combinations fail
  before speculative writes; distinguish facts from hardware hypotheses.

## Editing and validation

Follow [docs/CODING_STYLE.md](docs/CODING_STYLE.md) for owned C/C++: descriptive
names, explicit braces, readable formatting, and ownership/error/progress comments.
This style does not apply to Python; follow each module's conventions.

Dependencies are pinned submodules in `upstream/`. `libraries/` contains generated,
hash-verified selected trees. Put dependency changes in checked-in patches and
update recipe hashes; never leave a fix only in generated trees or a donor checkout.
Preserve licenses/notices. See [docs/DEPENDENCIES.md](docs/DEPENDENCIES.md).

| Command | Purpose |
| --- | --- |
| `git submodule update --init --recursive` | Explicit network initialization of pinned dependencies |
| `make deps` / `make doctor` | Offline source preparation / toolchain checks |
| `make format` / `make check-format` | Pinned formatter for owned C/C++ only |
| `make test-host` | ASan/UBSan C/C++ and Python unit/integration tests |
| `make` / `make release` | Debug / release native build and FIRM/ELF/layout validation |
| `make package` / `make package-release` | Build/test/package shortcuts |
| `python3 tools/package.py --mode debug` (or `release`) | Package matching verified artifacts without repeating the completed build/test sequence |
| `python3 tools/memory_report.py` | Regional budgets from available verified builds |
| `python3 tools/throughput_client.py --report local/<name>.json` | Upload, download and server-hash rates against a running console; see [testing](docs/TESTING.md#throughput-baseline) |
| `python3 tools/dependencies.py --verify-source` | Reconstruct and verify sources against pinned upstream plus patches |

Python tooling supports 3.9+. Local builds use devkitARM or the existing,
identity-checked `3dsfirmdev:latest` container; do not implicitly pull images or
install packages. Direct invocation:
`container run --rm -v "$(pwd):/app" -w /app 3dsfirmdev:latest make`.
Native debug/release builds must run sequentially because intermediates are shared.
IANA inputs are fetched with pinned checksums on first use; caches are in `build/`.
Host integration tests need loopback networking. CI uses Ubuntu 26.04, Clang 21,
the pinned formatter and a digest-pinned devkitPro image plus locally built FIRM
support tools; its environment is distinct from the Mac/container setup.

For focused logic/UI changes, run meaningful tests of production code. Cross-layer
changes require the full host suite. Native code, headers, dependency patches and
layout changes require affected native variants. Native builds treat warnings
as errors and limit every stack frame to 4 KiB, including at the release link;
fix the code or move the buffer rather than widening the documented exceptions
in `arm11/lvgl.mk`. ARM11 AXI has about 12 KiB free in debug: check
`tools/memory_report.py` when adding code that is not placed in FCRAM or DSP. Tests must be registered and
executed in `tools/test_host.py`; UI tests also link the real ThorVG C++ objects.
`tests/host/ftp_posix.c` adapts the actual FTP core, not a substitute server.

Docs-only edits need path/command checks and `git diff --check`, not hardware or
native rebuilds. However, `AGENTS.md`, tools and config are build identity inputs:
a later package requires fresh matching build/test stamps. Never rewrite stamps,
relabel a binary, or overwrite an immutable `dist/` bundle to bypass this check.

## Deployment and hardware work

The user operates the console. Known coverage includes Original 3DS XL and New
3DS XL with Luma3DS 13.4, Omada EAP660 and controlled Pi APs. Do not infer every
combination is covered. Reuse supplied environment details, but do not assume an
old IP, mounted card or running server is still current. Do not change APs for an
unrelated UI/deployment task or require long outages without a specific need.

Keep private credentials, firmware, keys, raw console logs and packet captures in
ignored `local/` paths, never Git or release assets. Stack dumps/FTP traces may
contain secrets. Firmware and saved profiles come from the user's own console;
no redistributed firmware packs, NAND exposure over FTP or NAND writes.

- **Mounted SD:** use a verified bundle and explicit mount path with
  `tools/prepare_sd.py --reuse-config` when an INI exists; use `--keep-old` for
  rollback. See the [deployment guide](docs/TESTING.md#sd-deployment). The helper
  requires an existing INI for `--reuse-config`: for intentional missing-INI
  testing, prepare in local staging and copy only the verified payload, preserving
  absence on the actual card. Do not create a private runtime INI just to satisfy
  the helper. Its `--enable-logs`, `--prompt-ssid` and `--from-m2-config` options
  are for legacy bundles, not the current unified INI.
- **FTP deployment:** supported to running firmftp or homebrew FTPd when requested.
  Use the supplied hostname, port and credentials; they may differ between servers.
  The product default is `firmftp.local:21`, not the historical port 2121. On macOS,
  if curl resolution stalls, try `dns-sd -G v4 <hostname>` and use its observed
  address rather than guessing. Keep credentials out of command arguments/logs.
  Prior private helpers in `local/` may be reused only after checking their hardcoded
  bundle, endpoint and assumptions; there is no generic public FTP-deploy CLI.
- Verify the bundle/manifest and prepare its payload through `prepare_sd` in local
  staging. Preserve remote INI contents or absence. Upload to a unique non-`.firm`
  temporary name, download/hash-verify, check for a final-name collision, then
  rename and read back the final file. Do not overwrite a different existing
  payload. Record the final name/hash and config-preservation result privately.
  If local write protection blocks publication, ask the operator to Allow changes;
  do not bypass the lock or report deployment complete from a successful upload.
- Prune only verified project payloads by exact filename/size/hash, using bundle
  history and explicit cleanup scope. Never broad-delete `*.firm`, replace boot.firm
  or modify bootloader settings. `payload-history.json` supports safe cleanup;
  milestone names in CI can be temporary test fixtures, not published binaries.
- For hardware tests, package first and prepare an exact-artifact `TEST_REQUEST.md`
  with build/source identities, filename/hash, changed uncertainty, permitted writes,
  steps, pass/failure conditions, shutdown and rollback. Use unique bounded test
  directories; cleanup only owned files/empty directories. No fill tests, deliberate
  power loss, card-wide deletion, formatting, OTP/fuse or calibration writes.
- Power off through the UI and eject mounted media normally. A cold launch is full
  power-off then direct chainload without HOME Menu. A generic “done” does not prove
  cold launch, normal boot, repetitions or all possible UI paths. Request only the
  changed uncertainty; collect saved logs over homebrew FTPd when available instead
  of requiring a card remount unnecessarily.

## Updater and release workflow

The updater is a manual Server action with explicit installation confirmation;
it does not check automatically. TLS validation and manifest/section hashes stay
mandatory. The client offers TLS 1.3 then 1.2, AEAD suites with ephemeral key
exchange only; `net_https.c` lists them and the host suite proves each one, so
change both together. TLS 1.3 key updates come from
`patches/mbedtls-tls13-key-update.patch`: a new Mbed TLS pin must carry it
forward or replace it with upstream support, keeping its tests. It replaces the checked loader-provided SD path, or offers a separate
confirmed fixed fallback when that path is missing/invalid. ARM9 owns publication,
backup/rollback and storage arbitration. See [docs/UPDATES.md](docs/UPDATES.md).

Keep two different validators distinct:

- `tools/verify_firm.py` checks our produced image against linker/ELF ownership,
  regions and permissions.
- `source/update.c` accepts Luma-compatible load layouts, not the running linker
  map: empty/reordered/shared sections, multiple sections per RAM region and optional
  ARM11 are allowed. File bounds, hashes, alignment, staging exclusion and the
  separate 4 MiB download cap remain. Do not reintroduce layout-specific whitelist
  gates when moving our code. Versions through v1.2.0 cannot install the layout
  introduced in v1.3.0; v1.3.0 can install v1.3.1, which relaxed the validator.

When the user requests publication:

1. Choose an unused version, update `include/release_version.h` (version and
   `FIRMFTP_RELEASE_DATE`, today's UTC date, never a future one) and
   `docs/RELEASE-NOTES.md`, record any migration constraints and validate changes.
2. Commit intended files, push the branch and an annotated matching `vX.Y.Z` tag.
   Never move a published tag or silently replace release assets.
3. Monitor the **tag run** in `.github/workflows/release.yml`. It reuses a successful
   non-PR `build.yml` run for the exact commit, waits for one in progress, or
   dispatches a build if no candidate artifact is reusable. Failed builds block
   publication; never substitute PR artifacts or a different commit. Branch success
   alone does not publish. See the release guide for grace/timeout/retry rules.
4. Confirm the public release and assets: versioned release FIRM, debug/release
   bundles, `SHA256SUMS`, and stable `update.json`. Prereleases omit that manifest.
   Releases upload as drafts, then publish; inspect a failed draft before retrying.
   Do not claim publication merely because the push or native build succeeded.

## Documentation and handoff

Keep this file a navigation/working guide, not a development diary. Behavior goes
in subsystem docs; ownership/layout in ARCHITECTURE; support scope in RELEASE;
source/license provenance in REFERENCES and dependency inventories. Completed test
requests, raw evidence, receipts and build chronology belong under ignored `local/`.
`TEST_REQUEST.md` holds only the active handoff. Legacy configs/schemas and historical
payload names may remain for compatibility/tests; do not rename serialized magic
or remove migration support solely to make names look current.

Use SOURCE_REVIEWED, HOST_TESTED, BUILD_VERIFIED, HARDWARE_PENDING/PASS/FAIL at their
actual scope. Normal in-app upgrades and the keyboard/timezone-picker interaction
have operator approval; that does not establish every editor, model, cold-launch
or release-install path.
Report what changed, checks/results, concrete artifacts and remaining uncertainty.
Do not claim commit, deployment, publication or hardware success without evidence.
