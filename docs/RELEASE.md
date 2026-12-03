# Support and release guidance

firmftp is a working standalone FTP server with Original 3DS XL coverage and
scoped New 3DS XL startup/service/shutdown coverage. No public release has been published. Support below summarizes observed
coverage; it does not imply that every combination has been tested on every build.

## Supported configurations

| Area | Tested coverage | Limits |
| --- | --- | --- |
| Console and launcher | Original 3DS XL, Luma3DS 13.4; direct cold launch, shutdown and normal boot afterward. New 3DS XL identified in console logs, with Pi WPA2-AES service and verified read-only FTP download; the debug and release memory-layout smoke checks also confirm direct cold launch, safe shutdown and normal boot afterward. | Coverage is scoped to the tested builds/features; other models are unverified. No retail-model whitelist; controller/radio/firmware identity checks remain mandatory. See [SDIO](SDIO.md). |
| Dependency integration | Updated lwIP and Mbed TLS/SHA-256 release on New 3DS XL: cold NAND NWM/saved-WPA2 startup, DHCP, mDNS, verified download, clean teardown, shutdown and normal boot. The combined FatFs/supplicant update passed debug/release cold NAND startup and short AP-outage recovery with verified reads, logged clean teardown and homebrew FTPd reachable afterward. Debug also checked WPA2 group-key renewal; release recovered one initial association disconnect through normal retry. | Scoped smoke only; upload, DHCP lease renewal, legacy security and original-model behavior were not retested. Coverage is scoped to these debug/release smokes; group-key renewal was specifically checked in debug. |
| Application lifecycle | Extracted lifecycle, diagnostics, network configuration and radio orchestration: debug and release New 3DS XL cold launches with NAND firmware/saved WPA2-AES, DHCP, short AP-outage recovery and two hash-verified downloads per variant. Manual/exit diagnostics, clean teardown and shutdown are logged; homebrew FTPd was reachable afterward. | Uploads, legacy modes, other models and revised screen labels were not retested for these refactors. |
| ARM11 memory layout | Debug and release DSP constants and unified FCRAM newlib heap on New 3DS XL: cold launch, NAND firmware loading, verified download, log display/scrolling, shutdown and normal boot. Debug also covers aligned allocation guards and L+R diagnostics; release uses newlib directly. | Current layout/allocator on original models remains pending. These scoped smoke checks do not establish whole-heap stress behavior or AP recovery. |
| Main network | TP-Link Omada EAP660, 2.4 GHz WPA2-CCMP on a WPA2/3 mixed SSID; DHCP, sustained transfers and AP-loss recovery | This is WPA2, not WPA3; no throughput or reconnect-time guarantee |
| Legacy networks | FreshTomato WPA1/TKIP and WPA1/AES connection and FTP traffic; WEP-128/open-system/slot 0 with explicit settings and static IPv4 | Router model/version was not recorded; legacy rekey, WPA2/TKIP, WEP-64/152, shared-key authentication, other WEP slots and WEP DHCP/reconnect are unverified |
| Firmware loading | NWM v11264 from SD and read-only NAND, with boot-initialized keys and with an explicit key file | The key-file test does not prove the file was necessary; other NWM/console variants are unverified |
| Saved networks | Explicit INI override; saved WPA2/DHCP and scoped hidden recovery. Debug/release New 3DS XL cold launches with three visible NAND profiles: WPA2/AES slot 3 selected over earlier WPA1/AES and Open slots; stronger-AP loss and deliberate wrong-key fallback; sole failed-profile retry after key restoration. Distinct protected passwords, DHCP and verified FTP reads, manual/exit diagnostics and clean teardown/shutdown; homebrew FTPd reachable afterward. Separate debug/release cold-launch coverage confirms saved WEP-128/open-system/key slot 0/DHCP between WPA2 and Open, verified reads and clean shutdown. | Release additionally passed hidden WPA2/WEP/Open fallback, two wrong-key profile rotation, Open preference and corrected-key retries. Release also passed saved WPA2 static IPv4 and recovery to/from two DHCP profiles with verified reads and clean logged teardown/shutdown. Release scan summaries confirmed stronger-profile selection in both directions across two cold launches and one equal-RSSI earlier-slot tie in a separate run. Direct WPA-versus-WEP ranking and broader security combinations remain unverified. See the scoped recovery evidence below. |
| FTP/storage | Binary and ASCII integrity, resume, metadata, UTF-8 names, file management, overwrite, full-SD export, locks, cancellation and log rotation | Staged ASCII lacks a dedicated hardware check; FAT operations are not power-loss atomic |
| IPC/FTP maintenance | Owned ARM9 filesystem/dispatch, shared synchronous and log IPC senders, and decomposed FTP command/completion/tick handlers: debug/release New 3DS XL cold launches with NAND firmware/saved networking, hash-verified downloads, binary/ASCII transfers, direct upload resume, Unicode names, metadata/listings and create/rename/delete operations. Manual/exit diagnostics and clean teardown are logged; homebrew FTPd was reachable afterward. | These smokes do not retest staged mode, cancellation, injected storage failures, AP recovery or other models. Timestamp consistency was checked, not RTC accuracy. |
| Ordinary client | Transmit, including cancellation/resume, overwrite and five overlapping transfers | More than five concurrent sessions and other ordinary clients lack equivalent coverage |
| Reliability | Mixed-transfer soak, client reconnects, AP-loss recovery, local shutdown | These checks cover specific builds and configurations, not exhaustive stress or worst-case latency |

Source review and host tests cover additional failure paths; they do not establish
physical compatibility. Test a concrete change or unsupported combination rather
than treating these limits as a requirement to repeat every past check.

## Operational limits

FTP is plaintext and intended for a trusted LAN. Credentials and file contents
are not encrypted. Full-SD export can expose private configuration and key files;
choose the export root accordingly. Writes require configuration and a per-boot
local unlock. [FTP behavior](FTP.md) defines path, upload and completion semantics.

Whole-file storage operations receive a ten-minute response allowance, while
ordinary operations and controller waits retain shorter deadlines. This is a
practical policy, not a universal bound for pathological FAT32 layouts or failing
SD media. [Storage timeouts](STORAGE-TIMEOUTS.md) explains its sizing and behavior.

Saved-profile selection prefers unfailed WPA2, WPA, WEP, then Open profiles, using
signal strength within each tier. Failed connection attempts move to an oldest-first
retry tier below unfailed profiles. Three-profile WPA2/WPA/Open selection and
fallback have scoped debug/release New 3DS XL/Pi hardware coverage with distinct protected
passwords, DHCP and verified reads. Separate debug/release coverage confirms saved
WEP-128 between WPA2 and Open. A combined release check passed hidden
WPA2/WEP/Open fallback and hidden-to-visible WPA2 recovery. With two deliberately
wrong AP keys, console logs confirmed WPA2 failure → WEP DHCP timeout → WPA2
failure → WEP timeout, then preference for restored Open and successful retries
after each protected key was corrected. All service checkpoints had verified
reads; cleanup and shutdown were logged. A separate release cold launch passed
saved WPA2 static IPv4 and recovery to/from both DHCP profiles, with verified
reads, clean teardown and logged shutdown. Per-profile scan summaries additionally
confirmed stronger-profile selection in both directions across two cold launches
near different WPA2 APs, with both profiles eligible/unfailed, FTP readiness and
clean logged shutdown. A separate recovery/read check observed one equal-reported-
RSSI earlier-slot tie. Direct WPA-versus-WEP ordering remains host-tested only. New 3DS XL/Pi WPA2-CCMP startup with an already
hidden saved SSID and recovery after a short hidden-AP outage both passed fresh
authenticated FTP download/hash checks. A visible-to-hidden recovery reached
association and M1/M2 handshake progress, then the radio signaled a target
assertion and service stopped safely. Correcting CREATE_PSTREAM to its native
63-byte body does not eliminate this failure: with three prior group rekeys at
30-second intervals, the original body passed and the corrected body both passed
and failed. Matching console/wireless evidence confirms the same target-error
pattern and clean teardown. The implicit-stream lifetime correction has scoped
guarded recovery passes with complete four-way handshakes, verified downloads,
no full radio restart and directly observed CREATE suppression. A controlled
comparison with identical diagnostics/layout reproduced duplicate CREATE and the
target error only in the control; the fixed image recovered. Both had two rescans
including AP_NOT_FOUND, with complete retained traces and clean shutdown logs.
A subsequent one-boot smoke test completed 30 alternating visible/hidden
transitions, 91 hash-verified downloads and no download retries. The retained full
console log contained no errors or target fault and included shutdown. This
supports the fix on the tested New 3DS XL/Pi WPA2-AES setup; it is not a general
failure-rate bound. Packet recording is reserved for focused debugging because
the USB monitor has shown reception gaps during longer runs.
These checks do not establish an effect of command length on failure probability.
A separate hidden-to-visible restart left polling alive but no disconnect event and no AP
association; START still shut down cleanly. A post-authentication idle keepalive
candidate failed startup with completed WPA authentication but no DHCP/IP
reception and was withdrawn. Reverting to the previous payload restored service
and a verified download with the same hidden AP settings. The missed-loss case
has one subsequent recovery pass with host-generated idle ARP announcements,
including fresh DHCP and a verified download. The triggering wireless exchange
and repeatability remain unverified; the firmware mechanism behind the earlier
keepalive candidate failure is unknown. Other hidden
security modes and explicit-INI hidden profiles remain unverified. See
[saved-network selection](SYSTEM-NETWORKS.md).

WPA3/PMF, IPv6, active FTP, FTPS/SFTP, enterprise Wi-Fi, AP mode and NTP are not
implemented. They are optional extensions. The RTC is treated as UTC; FAT uses a
configured fixed offset. A DHCP address change follows normal link recovery;
clients must reconnect to the current address.

Initial IPv4 mDNS hostname resolution, `_ftp._tcp` browsing and service lookup
(port and TXT path) have a `HARDWARE_PASS` using macOS on the documented console/AP.
Transmit connection and download using `firmftp.local:2121` also passed. Physical
multicast recovery remains unconfirmed; lifecycle/conflict/configuration behavior
has host coverage.
See [network discovery](NETWORK.md#local-network-discovery) for configuration,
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
part of the project. Fresh installations use the blank template with writes
disabled. See [setup](../README.md), [configuration](CONFIGURATION.md) and
[maintenance](MAINTENANCE.md).
