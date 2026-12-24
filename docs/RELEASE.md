# Support and release guidance

firmftp is a working standalone FTP server with Original 3DS XL and New 3DS XL
hardware coverage. Published builds are available from
[GitHub Releases](https://github.com/reanimus/firmftp/releases). Coverage below is scoped
to observed builds and configurations; it does not imply that every combination
has been tested on every build.

The support matrix records observations, not an exhaustive test plan. Host
regressions and debug/release build checks cover additional failure paths without
claiming hardware results. Use the matrix to choose a focused check for a changed
behavior rather than repeating all historical acceptance tests.

**Migration:** versions through v1.2.0 require manual FTP/SD installation of the
FCRAM layout introduced in v1.3.0. v1.3.0 can install v1.3.1 in-app; v1.3.1
relaxes layout validation to Luma's load rules. See [updates](UPDATES.md).

## Supported configurations

| Area | Tested coverage | Limits |
| --- | --- | --- |
| Console and launcher | Original 3DS XL and New 3DS XL, Luma3DS 13.4; direct cold launch, safe shutdown and normal boot afterward. Original 3DS XL with Luma3DS 13.5: launch, **Server → Power off** and a normal boot afterward on the debug build. The v1.5.0 release candidate, release variant, launched, served and shut down cleanly on that console; the operator reported a normal boot afterward | The previous DSP/FCRAM layout and allocator have debug/release coverage on New 3DS XL only. Other retail models are unverified. There is no model whitelist; controller/radio/firmware checks still gate initialization. |
| Performance boost | On New 3DS XL at 804 MHz with L2 enabled, the debug build completed five update checks during two concurrent downloads and shut down cleanly. | Shutdown interrupted both downloads before hash verification. Boost off, live switching and other New models remain unverified. |
| Tabview UI and application stack | Operator confirmed that Settings > Files remained open through connection completion without crashing with the guarded 64 KiB FCRAM stack | Scoped regression pass; not exhaustive settings navigation, stack stress, or separately confirmed cold-launch/shutdown coverage. |
| Settings and graphical interface | Operator confirmation of brightness/log settings, missing-INI startup/Save persistence, navigation and scrolling, login details, QWERTY keyboard and timezone map/search interaction. On an Original 3DS XL debug build the tile-based Login details, hidden and revealed, and the Status page of Server details were captured from the console, and the operator confirmed that the Network and About pages, page turning, the automatic 30-second close and the Sync time and Software update dialogs look right. The operator also ran the About page and Login details steps on the v1.5.0 release candidate and reported no problem. Three debug builds of the v1.5.1 log colors and themes were launched on the same Original 3DS XL: the operator cycled the first build's six themes, reported that they look all right and saved one; that `log_theme` line was read back from the console's INI, and the two later builds started with it. The console's log files from those sessions keep their level letters and end in clean shutdowns | Not exhaustive coverage of every editor, model, telemetry reading or failure path; no measured rendering-latency guarantee. Those pages and dialogs have the operator's confirmation but no capture, and only on that model. For v1.5.1, the System theme's magenta debug and brighter red rows, the four themes added last (Catppuccin Mocha, Tokyo Night, Atom One Dark, Rose Pine) and the clipped dropdown highlight were launched on that console but have no operator confirmation or capture; they are host-rendered and host-tested. The v1.5.1 release variant has not been launched on hardware. |
| Manual software updates | Operator independently verified successful upgrades, in addition to earlier release-check coverage (HARDWARE_PASS for normal upgrade use). An update check on an Original 3DS XL negotiated TLS 1.3 with ChaCha20-Poly1305 and reported the current version, on debug builds and on the v1.5.0 release candidate | No claim of every fallback destination, injected failure, power-loss outcome or model/version permutation. Those upgrades used TLS 1.2 with AES-128-GCM; no installation has run over TLS 1.3. The key-exchange group of that check was not recorded; key updates, downgrade refusals, AES-256-GCM and the other groups are host-tested only. |
| Clock synchronization | Operator confirmed manual synchronization on the release variant when NIST was the only source. On an Original 3DS XL debug build the console log shows the clock synced from Cloudflare and, a minute later, from the NTP Pool vendor zone, each within about a tenth of a second. The v1.5.0 release candidate synced from the vendor zone on the same console | Cloudflare has not been run on the release variant. No separate hardware claim for every network-failure path or RTC persistence scenario. |
| Runtime and dependencies | Pre-dashboard selected dependencies and extracted application/IPC/filesystem/FTP owners have scoped New 3DS XL debug/release cold-launch, NAND startup, transfer, diagnostics and shutdown coverage | Not a whole-heap/stack stress test, complete security audit or original-model retest. See [dependency assessment](DEPENDENCY-ASSESSMENT.md) and [architecture](ARCHITECTURE.md). |
| Main network | TP-Link Omada EAP660, 2.4 GHz WPA2-CCMP on a WPA2/3 mixed SSID; DHCP, sustained transfers and AP-loss recovery | This is WPA2, not WPA3; no throughput or reconnect-time guarantee. One baseline exists, with an unexplained slower run beside it: see [maintenance](MAINTENANCE.md#performance-and-responsiveness). |
| Signal indicator | On an Original 3DS XL debug build the Wi-Fi bars kept reporting for about fifteen minutes and through an update check; two statistics replies arrived after their deadline and were used | Replies that never arrive and the longer retry pauses are host-tested only. |
| Legacy networks | FreshTomato WPA1/TKIP and WPA1/AES connection and FTP traffic; explicit WEP-128/open-system/key slot 0/static IPv4. Current-pin saved-network tests additionally cover WPA1/AES and WEP-128/DHCP/recovery on Pi APs. | WPA1/TKIP was not retested on the current supplicant pin. Legacy rekey, WPA2/TKIP, WEP-64/152, shared-key authentication and other WEP slots remain unverified. |
| Firmware loading | NWM v11264 from SD and read-only NAND; boot-initialized keys and explicit key-file loading; New 3DS XL debug/release cold NAND startup | The key-file test does not prove that the file was necessary. Other NWM/crypto variants remain unverified. |
| Saved networks | Debug/release visible WPA2/WPA/Open and WPA2/WEP/Open fallback with distinct protected keys and DHCP. Release hidden WPA2/WEP/Open, failed-profile rotation, corrected-key retry, static/DHCP transitions, stronger-signal selection in both directions and one earlier-slot equal-RSSI tie. | Direct WPA-versus-WEP ranking, hidden WPA1 or TKIP profiles, explicit-INI hidden profiles and WPS-related secondary records remain unverified. See [coverage](SYSTEM-NETWORKS.md#hardware-coverage). |
| FTP/storage | Binary/ASCII integrity, resume, timestamps/listings, UTF-8 names, file management, overwrite, full-SD export, locks, cancellation and log rotation. Current owner/handler refactors have debug/release checks of binary/ASCII, direct resume and file management. On an Original 3DS XL debug build: append to an existing and to a missing file, `HASH`/`XSHA256` matching the bytes sent and read back, and refusal of new directories after **Protect files**. The v1.5.0 release candidate repeated the append and hash checks on that console and returned its own payload bit-exact. Left running on battery, it logged the low-battery lock at the console's 5% alarm and, 26 minutes later, the critical-battery shutdown at the 0% alarm; the log is complete through that final line and the next launch was normal. | Staged ASCII lacks a dedicated hardware check. No write was attempted while the battery lock was engaged and the console was not charged during the session, so the refusal and the release of the lock are host-tested only. Current refactor smokes did not repeat staged mode or cancellation; injected storage failures are host-tested. FAT operations are not power-loss atomic. |
| Ordinary client | Transmit, including cancellation/resume, overwrite and five overlapping transfers | More than five concurrent sessions and other ordinary clients lack equivalent coverage. |
| Discovery | macOS mDNS resolution, FTP service browse/lookup and Transmit connection/download by hostname | Multicast recovery, custom names and conflicts retain host coverage without dedicated hardware confirmation. |
| Reliability | Mixed-transfer soak, client reconnects, AP-loss recovery and local shutdown; fixed stream lifetime passed 30 visibility transitions with verified reads on New 3DS XL/Pi WPA2-AES. One unplanned SD command failure on an Original 3DS XL debug build, after the card was knocked while storage was idle: the log file stopped with `sync failed (result 8)`, the screen log and FTP continued, and a host file-system check afterwards found the volume consistent, the log complete up to the failure and the deployed payload unchanged. | Scoped observations, not exhaustive stress, a general failure-rate bound or worst-case latency guarantee. Two downloads were refused or cut off in the minutes after that SD failure, before the card was removed; their cause was not recorded. |

Source review and host tests cover additional failure paths; they do not establish
physical compatibility. Test a concrete change or unsupported combination rather
than treating these limits as a requirement to repeat every past check. A logged
clean teardown or reachable homebrew FTPd does not by itself confirm normal boot;
retain operator observations at their actual scope.

## Operational limits

FTP is plaintext and intended for a trusted LAN. Credentials and file contents
are not encrypted. Full-SD export can expose private configuration and key files;
keep access on a trusted LAN. With write protection enabled, writes require
local unlock and recovery relocks them. Disabling protection allows authenticated
writes without a local unlock. [FTP behavior](FTP.md) defines path, upload and completion
semantics.

Whole-file storage operations receive a ten-minute response allowance, while
ordinary operations and controller waits retain shorter deadlines. This is a
practical policy, not a universal bound for pathological FAT32 layouts or failing
SD media. [Storage timeouts](STORAGE-TIMEOUTS.md) explains its sizing and behavior.

Saved-profile selection prefers unfailed WPA2, WPA, WEP, then Open profiles, using
signal strength within each tier. Failed attempts enter an oldest-first retry tier
below all unfailed profiles. Startup AP absence and recoverable link loss retry
until service returns or the operator exits; individual attempts have deadlines.
See [saved-network selection](SYSTEM-NETWORKS.md) for credential/IP pairing,
hidden discovery and diagnostic interpretation.

The reconnect target assertion is addressed by the
[implicit-stream lifetime correction](RADIO.md#implicit-best-effort-stream-lifetime),
not by the 63-byte command-length correction alone. A controlled comparison and
30-transition read check support the fix on the tested New 3DS XL/Pi WPA2-AES
setup. The separate missed-loss case has scoped recovery coverage using
[idle ARP announcements](NETWORK.md#idle-uplink-announcement); the precise triggering
wireless exchange remains unverified. Firmware idle keepalive remains disabled.
Keep packet recording for focused debugging: the USB monitor has reception gaps
during longer runs.

WPA3/PMF, IPv6, active FTP, FTPS/SFTP, enterprise Wi-Fi and AP mode are not
implemented. They are optional extensions. The RTC is treated as UTC; FAT uses a
selected IANA timezone, or the legacy fixed offset when no zone is selected. A DHCP address change follows normal link recovery;
clients must reconnect to the current address. General ordered FTP command
pipelining is deliberately not promised; use parallel sessions.

mDNS is local-link discovery, not a router DNS registration or an Internet service.
Clients can retain stale records after shutdown until their TTL expires. See
[network discovery](NETWORK.md#local-network-discovery) for configuration,
cache limitations and the focused client check.

## Build, bundle and upgrade

Run native debug/release builds sequentially because intermediates are shared:

```sh
make doctor
make test-host
make
make release
python3 tools/package.py --mode debug
python3 tools/package.py --mode release
```

The Python packager requires matching verified build/test inputs and refuses
stale artifacts. Builds use the pinned existing `3dsfirmdev` container or the
local toolchain described in [testing](TESTING.md); they do not pull a floating image.

Each immutable bundle contains the FIRM, symbols/maps, corresponding source and
patch, notices, dependency/tool identities, blank configuration/defaults,
setup/client tools, current guides and an artifact-specific smoke procedure.
Build/test manifests describe that bundle. Historical run reports and console
logs are excluded, as are firmware, keys, private INIs and packet captures.
Git tracks source, dependency pins, reproducible patches, tests and current guides.
Per-run reports stay under ignored `local/`; generated bundles stay under `dist/`.

Preserve the private INI and any intentional SD firmware override. Deploy with:

```sh
python3 tools/prepare_sd.py --bundle dist/<build-id> --sd-root <mounted-card> --reuse-config --keep-old
```

Keep a verified bundle for rollback. Do not replace `boot.firm`. The deployment
helper's exact-hash payload inventory is operational cleanup metadata and remains
part of the project. Fresh installations may omit the INI and use `root` / `alpine` with writes
protected; the public template uses the same values. See [setup](../README.md), [configuration](CONFIGURATION.md) and
[maintenance](MAINTENANCE.md).

## Tagged GitHub releases

Set `include/release_version.h` to the intended stable version before building,
and set `FIRMFTP_RELEASE_DATE` in the same file to the current UTC date. That
date becomes the updater's [clock floor](UPDATES.md#clock-floor): it must not
be in the future, and the build and tag tooling reject it if it is. A date
left over from an earlier release only draws a warning on the tag run. Then
push an annotated matching `vMAJOR.MINOR.PATCH` tag on the commit to release,
for example (only if that tag is unused):

```sh
git tag -a v1.1.0 -m "firmftp 1.1.0"
git push origin v1.1.0
```

Use an unused version; do not move published tags. Tags such as `v1.0.0-rc.1`
are marked as prereleases. `.github/workflows/build.yml` validates branch pushes,
PRs and manual dispatches: formatting, host tests, both builds and both packages.
Non-PR builds retain a `verified-release` candidate artifact for seven days.

`.github/workflows/release.yml` handles tags without duplicating that work. It
selects a successful build of the exact commit, from this repository's build
workflow and a push/manual-dispatch event. A pending build is awaited; a failed
build must be fixed or rerun. After a 90-second registration grace period, missing
or expired artifacts cause one manual build dispatch at the tag. Publication
waits up to 45 minutes, then fails with instructions to retry after validation.
A tag-only push and a delayed tag therefore work without requiring a fresh branch
push. The workflow must already exist on the default branch for dispatch.

The selector has `actions: write` only to request that build. The publisher has
`actions: read` to download its artifact and `contents: write` to create the
release. It checks commit, version, exact file inventory and hashes before using
those bytes. The entire selected build run must succeed, including formatting;
PR/fork artifacts and older successful runs hidden behind a newer failed run are
not accepted. No personal access token is required. Branch/PR runs cannot publish.

Assets include `firmftp-vVERSION.firm` (the release variant), both immutable
bundle ZIPs with symbols/source/license information, and `SHA256SUMS`. Stable
releases also include `update.json`, generated from the verified release build;
its semantic version must match the tag and compiled version header. See
[the manifest and updater contract](UPDATES.md). The FIRM
is copied from the verified release build; its embedded build ID still identifies
its content rather than being rewritten to the tag. Download the FIRM to
`sd:/luma/payloads/`; existing private settings remain on SD. This publishes a
GitHub asset, not an automatic update of a running console.

The workflow verifies downloaded candidate checksums, uploads to a draft before
publishing, and refuses to replace an existing release. A failed upload can leave
a draft: inspect/remove that incomplete draft before rerunning the tag workflow.
Never delete a published release to retry it; use a new version. CI artifact
retention is seven days; published release assets are separate.

No tag/release is created merely by editing this workflow or pushing a branch.

## Manual updater coverage

The operator has independently verified successful upgrades (HARDWARE_PASS for
normal installation use), in addition to release-check coverage. Host tests cover
validation, storage failure/rollback and transport paths; native debug/release
builds pass. Do not extend the operator's confirmation to every fallback path,
power-loss case or model/version combination. It also predates TLS 1.3 and the
added cipher suites and key-exchange group; see the
[validation boundary](UPDATES.md#validation-boundary) for how one update check
confirms them on a console.

The v1.0.0 release has no updater manifest. Stable releases starting with v1.1.0
publish one through the tagged-release workflow.
