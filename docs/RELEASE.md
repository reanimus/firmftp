# Release status

firmftp is a working standalone FTP server for the documented 3DS XL/Luma3DS
setup. This document describes the current implementation and the evidence for
individual artifacts; it does not claim compatibility with every console or AP.
No public release has been published. [Current status](STATUS.md) and the
[hardware evidence index](TESTING.md#hardware-evidence-and-support) retain exact
pass, fail and unverified scopes.

## Hardware-tested baseline

The deployed release is **`firmftp-release-d44726cacf87`**, with the practical
[storage timeout policy](STORAGE-TIMEOUTS.md). Its ordinary-card regression passed,
including scripted resume/file management, operator-confirmed cold launch, normal
boot and Transmit overwrite. The prior release `ac6ba6670f88` remains on SD for
rollback. Its matching debug is the latest hardware-tested debug payload; its
broader recovery evidence remains scoped to that build.

| Artifact | Bytes | SHA-256 | Evidence |
| --- | ---: | --- | --- |
| `firmftp-release-d44726cacf87` | 489984 | `36323dabb3997a4afd09b8d46cc642e1f7fb36cca19f65e1f78db087c5a9adf9` | BUILD_VERIFIED; deployed; ordinary-card regression, cold launch, normal boot and Transmit overwrite passed |
| `firmftp-debug-ac6ba6670f88` | 504832 | `3103e18c7dd3483023054c384c0cf89c4e113f69e91e6089bc10f105c5b7dd53` | BUILD_VERIFIED; cold startup, mixed binary/ASCII integrity, AP recovery, SD readback and shutdown passed |
| `firmftp-release-ac6ba6670f88` | 485888 | `357639b116da90f064294a0453fedca8d1eb4480c3247b8575c7f65b24ac5775` | BUILD_VERIFIED; retained rollback; NAND cold startup, binary/ASCII integrity, SD readback and shutdown passed |

The storage-timeout build passed 35 C sanitizer runs, 203 Python tests, formatting
for 126 owned files and both native variant checks. Its release bundle is
`dist/firmftp-release-d44726cacf87.zip`; see
[hardware evidence](../tests/hardware/STORAGE-TIMEOUTS-001-result.json).

Earlier [build evidence](../tests/hardware/REVIEW-HARDENING-003-build.json): 35 C sanitizer
runs, 203 Python tests, formatting for 124 owned files and both native variants
passed. The verified debug bundle is `dist/firmftp-debug-ac6ba6670f88.zip`.
[Hardware result](../tests/hardware/REVIEW-VALIDATION-001-result.json): ten checked
jobs, write relock and renewed integrity after AP loss; clean shutdown and normal
boot confirmed. Saved-network NAND access passed, but Wi-Fi firmware came from
an SD override. The [release run](../tests/hardware/REVIEW-RELEASE-001-result.json)
then passed NAND firmware extraction through the new IPC guards, applying one
key-database entry, plus one binary/ASCII round and clean shutdown. Its bundle is
`dist/firmftp-release-ac6ba6670f88.zip`. The SD firmware override was restored
afterward. Immutable bundles retain their original contents and records.

## Implemented behavior

- Native `.firm` startup through an existing chainloader, without Nintendo OS
  services. Wi-Fi firmware loads read-only from the installed NWM title on
  SysNAND unless explicit SD firmware files are provided. Boot-initialized AES
  keys or an optional console key database are supported. NAND is never exported
  through FTP. [Firmware loading and validation limits](FIRMWARE.md).
- WPA2-Personal/CCMP by default; explicit WPA1/TKIP, WPA1/AES, WPA2/TKIP and static
  WEP are implemented without silent downgrade. WPA authentication/rekey uses
  upstream wpa_supplicant. Hardware coverage varies by mode as listed below.
- Wi-Fi credentials and DHCP/static IPv4 can be configured in one INI. With no
  explicit SSID, compatible saved system profiles load from NAND with their
  paired IP settings; INI Wi-Fi/IP values are ignored in that mode. An explicit
  SSID bypasses saved-profile loading. [Configuration](CONFIGURATION.md).
- Persistent startup/reconnection attempts until local cancellation, with bounded
  individual operations. Link loss invalidates old IP/session state and relocks
  FTP writes. [Saved-network selection limits](SYSTEM-NETWORKS.md).
- Passive FTP (`PASV`/`EPSV`), 1–32 sessions, directory browsing and file
  management, binary/ASCII transfers, binary resume, UTF-8 names and
  machine-readable listings/timestamps. [Exact command contract](FTP.md).
- Configurable SD export root, including the whole card. Sensitive roots warn;
  missing or ambiguous roots fail closed. Default root is `sd:/ftp/`.
- Writes disabled by default and requiring local X unlock when configured.
  Staged uploads remain the default; direct uploads retain interrupted contents
  for resume across reconnect or reboot. File/ancestor locking protects active
  operations; FAT operations are not power-loss atomic.
- Bounded screen scrollback, independent display/file log levels, rotating file
  logs, periodic synchronization and immediate error sync. START drains storage
  and powers off; L+R requests detailed diagnostics. Runtime status reflects the
  current FTP/write/root state.

## Hardware evidence

Evidence is scoped to one **3DS XL with Luma3DS 13.4**. The normal network uses
TP-Link Omada EAP660 APs with WPA2/3 mixed security negotiated as WPA2-CCMP.
Legacy-mode testing used FreshTomato; its router model/version was not recorded.

| Area | Recorded result |
| --- | --- |
| Storage timeout regression | [STORAGE-TIMEOUTS-001](../tests/hardware/STORAGE-TIMEOUTS-001-result.json): release `d44726cacf87`, ordinary-card upload/download, resume, metadata, UTF-8, rename/deletion and logged shutdown; operator-confirmed cold launch, normal boot and Transmit overwrite |
| Release/NAND check | [REVIEW-RELEASE-001](../tests/hardware/REVIEW-RELEASE-001-result.json): release `ac6ba6670f88`, NAND NWM v11264 with one key-database entry, saved WPA2/DHCP, binary/ASCII integrity, SD readback, clean shutdown and normal boot |
| Review regression | [REVIEW-VALIDATION-001](../tests/hardware/REVIEW-VALIDATION-001-result.json): debug `ac6ba6670f88`, cold launch, ten binary/ASCII jobs, AP-loss recovery in 68.558 seconds, SD readback and clean shutdown; saved profile from NAND, firmware from SD |
| Latest WEP-128 check | [WEP-KEY-LIFETIME-001](../tests/hardware/WEP-KEY-LIFETIME-001-result.json): explicit INI, open-system auth, slot 0, static IPv4; login/listings, a 561,636-byte completed download, zero target decryption errors and clean teardown on `e164b29ab060` |
| Restored WPA2 configuration | [WPA2-RESTORE-001](../tests/hardware/WPA2-RESTORE-001-result.json): the same debug build loaded one NAND-saved WPA2/AES profile, obtained DHCP, accepted login and completed listings; clean teardown, no ERROR logs or storage I/O errors |
| WPA1/TKIP and WPA1/AES | [TKIP-KEY-ORDER-001](../tests/hardware/TKIP-KEY-ORDER-001-result.json) and [LEGACY-WIFI-AES-001](../tests/hardware/LEGACY-WIFI-AES-001-result.json): initial keys, static IPv4 and FTP traffic passed on `5145d50dab1e` |
| NAND firmware loading | [NAND-002](../tests/hardware/NAND-002-result.json) and [NAND-003](../tests/hardware/NAND-003-result.json): installed NWM v11264 loaded with boot-initialized keys and with an explicit key-file entry; the latter does not prove that entry was necessary |
| Saved system networks | [SYSTEM-NETWORK-001](../tests/hardware/SYSTEM-NETWORK-001-result.json): one saved WPA2 profile, paired DHCP, browsing/download; [SYSTEM-NETWORK-002](../tests/hardware/SYSTEM-NETWORK-002-result.json): explicit-SSID bypass with static IPv4 |
| Earlier release-mode check | [NAMING-001](../tests/hardware/NAMING-001-result.json): release `5c794d7df4c4`, concurrent binary/ASCII integrity, group rekey, SD readback and shutdown |
| Mixed transfers and recovery | [RELIABILITY-001](../tests/hardware/RELIABILITY-001-result.json): 1813.146 seconds, 246 checked jobs and six GTK updates; the combined procedure then failed its stale-socket check. [RELIABILITY-002](../tests/hardware/RELIABILITY-002-result.json): corrected client passed invalidation, relock and post-recovery integrity |
| Ordinary client | [TRANSMIT-ASCII-003](../tests/hardware/TRANSMIT-ASCII-003-result.json): Transmit 5.11.7 binary/ASCII integrity and five parallel transfers on its named artifact |
| Other features | [Testing index](TESTING.md): file management, confinement, timestamps/UTF-8, resume, cancellation, log levels and rotation, each tied to its tested artifact |

The earlier WPA2-RESTORE-001 check covered connection and browsing only; the
review regression adds binary/ASCII integrity and recovery. The WEP download
completed without an independent host SHA-256. Dash-prefixed listing requests
in the earlier WEP and WPA2-restore runs returned 550 before successful fallback;
LIST arguments deliberately remain literal paths.

The WEP defect was in credential ownership: startup/reload erased INI keys before
later authentication read the WEP key. The fix retains private material until
authentication copies it, then erases it. A host regression follows actual INI
parsing, preparation, config erasure and delayed key submission. All earlier
failed ordering/key-slot experiments remain archived; they do not become passes
retroactively. [Source analysis and limits](WEP-NATIVE-ORDER.md).

## Remaining validation and limits

[Maintenance](MAINTENANCE.md) tracks unresolved review questions and prioritized
engineering work. The combinations below are coverage limits, not requests to
repeat every historical test.

- Release `d44726cacf87` passed an ordinary-card regression with firmware from
  SD. Its 11 ms maximum observed FTP filesystem latency does not validate a
  ten-minute hardware operation. It has no new long soak or AP-loss test.
- The NAND-loading/mixed-transfer smoke run belongs to release `ac6ba6670f88`,
  and the recent AP-loss pass to its matching debug. The NAND test applied a
  key-database entry and does not independently establish boot-key-only loading.
- WPA2/TKIP and legacy WPA group rekeying remain hardware-unverified. WEP-64/152,
  shared-key auth, other slots, saved WEP profiles, DHCP and reconnect have host
  coverage but no scoped hardware pass.
- Multiple saved-profile selection and saved static IPv4 remain unverified on
  hardware. Each scan currently attempts the strongest compatible candidate;
  wrong saved credentials can repeatedly select it instead of trying another.
  Hidden SSIDs absent from the passive scan are not discovered.
- Staged ASCII lacks a dedicated hardware run. Other console models, APs and
  firmware variants remain unverified. The original ten explicitly recorded
  cold-launch/normal-boot observations are incomplete; ordinary use can supply
  further evidence without a new repeat-launch request here.
- WPA3, IPv6, active FTP, FTPS/SFTP, enterprise Wi-Fi and AP mode are not
  implemented by this native adapter. They are optional scope expansions.

A DHCP address change follows normal recovery; it is not a distinct acceptance
gate. Clients must use the current address. Failure to reach an old address
cannot by itself prove whether server-side stale-session invalidation occurred.
No throughput/latency guarantee is made. FTP is plaintext and intended for a
trusted LAN; full-SD export includes private configuration/key files like any
other SD content. [Operational limits](FTP.md).

## Build, bundle and upgrade

```sh
make doctor
make test-host
make
make release
python3 tools/package.py --mode debug
python3 tools/package.py --mode release
```

Native builds run sequentially because intermediates are shared. `make package`
and `make package-release` rebuild, test and package their variants. The Python
packager accepts only matching verified build/test inputs and refuses stale
artifacts. Builds use the pinned existing `3dsfirmdev` container or the documented
local toolchain; they do not pull a floating image.

Each immutable bundle contains the FIRM, symbols/maps, corresponding source and
patch, notices, dependency/tool identities, blank configuration/defaults reference,
setup/client tools, documentation and sanitized evidence. Firmware blobs, console
keys, private INI files and packet captures are excluded. Git stores source,
dependency pins, reproducible patches and sanitized records, not `local/`, `dist/`
or generated binaries. [Dependency maintenance](DEPENDENCIES.md).

Existing explicit WPA2 configurations remain valid; no migration is required.
Keep the private INI and any intentional SD firmware override. Use
`tools/prepare_sd.py --bundle dist/<build-id> --sd-root <mounted-card> --reuse-config`
for a verified bundle; add `--keep-old` when retaining a rollback payload. Do not
replace `boot.firm`. Preserve an appropriate verified host bundle for rollback.
Fresh installations start from the blank template with writes disabled. See
[setup](../README.md), [configuration](CONFIGURATION.md) and [deployment](TESTING.md).

Documentation refresh and Git commits do not publish a release, deploy a new
payload or rewrite the evidence attached to previously tested binaries.
