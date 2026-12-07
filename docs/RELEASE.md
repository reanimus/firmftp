# Support and release guidance

firmftp is a working standalone FTP server with Original 3DS XL and New 3DS XL
hardware coverage. Published builds are available from
[GitHub Releases](https://github.com/reanimus/firmftp/releases). Coverage below is scoped
to observed builds and configurations; it does not imply that every combination
has been tested on every build.

TF-PSA-Crypto 1.3.0 has a scoped debug cold-start/authentication/rekey/download
pass. Migration validation is complete at that scope; controlled recovery and a
release-specific hardware run were not repeated. The broader support evidence
below predates that change; see [crypto validation](CRYPTO.md).

The LVGL dashboard/log viewer, touch input and DSP executable layout are HOST_TESTED and
BUILD_VERIFIED in debug and release. Scoped debug hardware observations confirm
navigation, bounded scrolling, populated Wi-Fi signal readings and the
username-first Login details dialog with explicit password reveal; a verified
FTP read also passed. Charging indication was observed with a polling delay;
the interrupt-driven refresh remains HARDWARE_PENDING. These observations do not
establish signal calibration, all telemetry accuracy or a release-specific UI
pass. The operator reported the focused Settings brightness/log-level/save check
looking good. This is not a photometric calibration measurement or coverage of
all panel models. The username/password keyboard, live credential updates and endpoint/file-log
settings, fixed whole-SD sharing, write policy, advanced preferences, passive-range editing and the normalized
brightness slider remain
HARDWARE_PENDING. The operator reported that the embedded-timezone debug build
works well; this does not establish a release-specific pass, explicit cold-boot
scope, or every settings editor/persistence path. See [interface](INTERFACE.md) and the [hardware handoff](../TEST_REQUEST.md), when a check is requested.

The operator reports the SVG timezone picker working nicely and the staggered
QWERTY keyboard looking good on the deployed debug build (scoped HARDWARE_PASS).
The associated executable FCRAM layout has native debug/release validation.
This observation does not establish a release-specific hardware pass, measured
render latency, cold-launch/shutdown scope or every settings persistence path.

**Upgrading to v1.3.0:** copy the new FIRM using SD or FTP; v1.2.0 and earlier
in-app validators reject its changed FCRAM layout. See [release notes](RELEASE-NOTES.md).

Version 1.3.1 replaces updater-specific layout windows with Luma-compatible
validation; v1.3.0 can install it in-app. The change retains bounded reads,
hashes and the 4 MiB download cap. See [validation rules](UPDATES.md#load-layout-validation).

## Supported configurations

| Area | Tested coverage | Limits |
| --- | --- | --- |
| Console and launcher | Original 3DS XL and New 3DS XL, Luma3DS 13.4; direct cold launch, safe shutdown and normal boot afterward | The previous DSP/FCRAM layout and allocator have debug/release coverage on New 3DS XL only. Other retail models are unverified. There is no model whitelist; controller/radio/firmware checks still gate initialization. |
| Tabview UI and application stack | Operator confirmed that Settings > Files remained open through connection completion without crashing with the guarded 64 KiB FCRAM stack | Scoped regression pass; not exhaustive settings navigation, stack stress, or separately confirmed cold-launch/shutdown coverage. |
| Runtime and dependencies | Pre-dashboard selected dependencies and extracted application/IPC/filesystem/FTP owners have scoped New 3DS XL debug/release cold-launch, NAND startup, transfer, diagnostics and shutdown coverage | Not a whole-heap/stack stress test, complete security audit or original-model retest. See [dependency assessment](DEPENDENCY-ASSESSMENT.md) and [architecture](ARCHITECTURE.md). |
| Main network | TP-Link Omada EAP660, 2.4 GHz WPA2-CCMP on a WPA2/3 mixed SSID; DHCP, sustained transfers and AP-loss recovery | This is WPA2, not WPA3; no throughput or reconnect-time guarantee. |
| Legacy networks | FreshTomato WPA1/TKIP and WPA1/AES connection and FTP traffic; explicit WEP-128/open-system/key slot 0/static IPv4. Current-pin saved-network tests additionally cover WPA1/AES and WEP-128/DHCP/recovery on Pi APs. | WPA1/TKIP was not retested on the current supplicant pin. Legacy rekey, WPA2/TKIP, WEP-64/152, shared-key authentication and other WEP slots remain unverified. |
| Firmware loading | NWM v11264 from SD and read-only NAND; boot-initialized keys and explicit key-file loading; New 3DS XL debug/release cold NAND startup | The key-file test does not prove that the file was necessary. Other NWM/crypto variants remain unverified. |
| Saved networks | Debug/release visible WPA2/WPA/Open and WPA2/WEP/Open fallback with distinct protected keys and DHCP. Release hidden WPA2/WEP/Open, failed-profile rotation, corrected-key retry, static/DHCP transitions, stronger-signal selection in both directions and one earlier-slot equal-RSSI tie. | Direct WPA-versus-WEP ranking, hidden WPA1 or TKIP profiles, explicit-INI hidden profiles and WPS-related secondary records remain unverified. See [coverage](SYSTEM-NETWORKS.md#hardware-coverage). |
| FTP/storage | Binary/ASCII integrity, resume, timestamps/listings, UTF-8 names, file management, overwrite, full-SD export, locks, cancellation and log rotation. Current owner/handler refactors have debug/release checks of binary/ASCII, direct resume and file management. | Staged ASCII lacks a dedicated hardware check. Current refactor smokes did not repeat staged mode or cancellation; injected storage failures are host-tested. FAT operations are not power-loss atomic. |
| Ordinary client | Transmit, including cancellation/resume, overwrite and five overlapping transfers | More than five concurrent sessions and other ordinary clients lack equivalent coverage. |
| Discovery | macOS mDNS resolution, FTP service browse/lookup and Transmit connection/download by hostname | Multicast recovery, custom names and conflicts retain host coverage without dedicated hardware confirmation. |
| Reliability | Mixed-transfer soak, client reconnects, AP-loss recovery and local shutdown; fixed stream lifetime passed 30 visibility transitions with verified reads on New 3DS XL/Pi WPA2-AES | Scoped observations, not exhaustive stress, a general failure-rate bound or worst-case latency guarantee. |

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

Manual NIST time sync from the Server tab is HARDWARE_PASS based on operator
feedback on the release variant. Reboot persistence and failure paths have not
been separately confirmed on hardware.
It sets raw RTC UTC and preserves Nintendo's separate OS offset.

## Tagged GitHub releases

Set `include/release_version.h` to the intended stable version before building,
then push an annotated matching `vMAJOR.MINOR.PATCH` tag on the commit to release,
for example (only if that tag is unused):

```sh
git tag -a v1.1.0 -m "firmftp 1.1.0"
git push origin v1.1.0
```

Use an unused version; do not move published tags. Tags such as `v1.0.0-rc.1`
are marked as prereleases. The tag's workflow runs formatting, host tests,
both native builds and both package checks. Only when all succeed does the
publish job use its scoped `contents: write` token to create a GitHub Release.
No personal access token is required. Ordinary branch/PR runs cannot publish.

Assets include `firmftp-vVERSION.firm` (the release variant), both immutable
bundle ZIPs with symbols/source/license information, and `SHA256SUMS`. Stable
releases also include `update.json`, generated from the verified release build;
its semantic version must match the tag and compiled version header. See
[the manifest and updater contract](UPDATES.md). The FIRM
is copied from the verified release build; its embedded build ID still identifies
its content rather than being rewritten to the tag. Download the FIRM to
`sd:/luma/payloads/`; existing private settings remain on SD. This publishes a
GitHub asset, not an automatic update of a running console.

The workflow uploads to a draft before publishing, verifies the transferred
checksums, and refuses to replace an existing release. A failed upload can leave
a draft: inspect/remove that incomplete draft before rerunning the tag workflow.
Never delete a published release to retry it; use a new version. CI artifact
retention is seven days; published release assets are separate.

No tag/release is created merely by editing this workflow or pushing a branch.

## Manual updater coverage

The manual HTTPS updater is HOST_TESTED and BUILD_VERIFIED in both variants.
The operator reports the corrected release update check working (HARDWARE_PASS
for that check). Its HTTP scratch is heap-owned and both modes enforce a small
adapter stack frame. Exact loader-path confirmation and replacement/relaunch on
SD remain HARDWARE_PENDING; cold-launch and shutdown scope were not separately
confirmed for this retry.
The v1.0.0 release has no updater manifest. Stable releases starting with v1.1.0
publish one through the tagged-release workflow.
