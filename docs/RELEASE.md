# Release status

firmftp is a working standalone FTP server for the documented 3DS XL/Luma3DS
setup. This document describes the current implementation and the evidence for
individual artifacts; it does not claim compatibility with every console or AP.
No public release has been published. [Current status](STATUS.md) and the
[hardware evidence index](TESTING.md#hardware-evidence-and-support) retain exact
pass, fail and unverified scopes.

## Latest verified artifacts

The latest hardware-tested debug payload is **`firmftp-debug-e164b29ab060`**.
Its matching release build passed compilation and native validation, but has not
received a hardware smoke test. Earlier release-mode passes remain evidence for
their own artifacts, not for this release binary.

| Artifact | Bytes | SHA-256 | Evidence |
| --- | ---: | --- | --- |
| `firmftp-debug-e164b29ab060` | 499200 | `6c4fe78767b73bcf5d2d9b9f8a3c45216045ad524563763eb5e683259308e7db` | BUILD_VERIFIED; WEP-128 login/listings/download and restored WPA2 login/listings passed |
| `firmftp-release-e164b29ab060` | 484864 | `223e3f16dee33d33a6c1ad4a2c8e4ae3d59f04a62521a18ef90d12dda582b2fa` | BUILD_VERIFIED; HARDWARE_PENDING |

[Build evidence](../tests/hardware/WEP-KEY-LIFETIME-001-build.json): 34 C
ASan/UBSan runs, 198 Python tests, formatting for 121 owned files, and both
variants' FIRM/ELF/map/CPU/ABI validation passed. The verified debug bundle is
`dist/firmftp-debug-e164b29ab060.zip`. Subsequent documentation/evidence updates
do not change that immutable bundle. README is a build input, so a rebuild of
the refreshed source will receive a new identity even though runtime code is
unchanged. Do not relabel an old payload with a new source revision or digest.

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
| Latest WEP-128 check | [WEP-KEY-LIFETIME-001](../tests/hardware/WEP-KEY-LIFETIME-001-result.json): explicit INI, open-system auth, slot 0, static IPv4; login/listings, a 561,636-byte completed download, zero target decryption errors and clean teardown on `e164b29ab060` |
| Restored WPA2 configuration | [WPA2-RESTORE-001](../tests/hardware/WPA2-RESTORE-001-result.json): the same debug build loaded one NAND-saved WPA2/AES profile, obtained DHCP, accepted login and completed listings; clean teardown, no ERROR logs or storage I/O errors |
| WPA1/TKIP and WPA1/AES | [TKIP-KEY-ORDER-001](../tests/hardware/TKIP-KEY-ORDER-001-result.json) and [LEGACY-WIFI-AES-001](../tests/hardware/LEGACY-WIFI-AES-001-result.json): initial keys, static IPv4 and FTP traffic passed on `5145d50dab1e` |
| NAND firmware loading | [NAND-002](../tests/hardware/NAND-002-result.json) and [NAND-003](../tests/hardware/NAND-003-result.json): installed NWM v11264 loaded with boot-initialized keys and with an explicit key-file entry; the latter does not prove that entry was necessary |
| Saved system networks | [SYSTEM-NETWORK-001](../tests/hardware/SYSTEM-NETWORK-001-result.json): one saved WPA2 profile, paired DHCP, browsing/download; [SYSTEM-NETWORK-002](../tests/hardware/SYSTEM-NETWORK-002-result.json): explicit-SSID bypass with static IPv4 |
| Earlier release-mode check | [NAMING-001](../tests/hardware/NAMING-001-result.json): release `5c794d7df4c4`, concurrent binary/ASCII integrity, group rekey, SD readback and shutdown |
| Mixed transfers and recovery | [RELIABILITY-001](../tests/hardware/RELIABILITY-001-result.json): 1813.146 seconds, 246 checked jobs and six GTK updates; the combined procedure then failed its stale-socket check. [RELIABILITY-002](../tests/hardware/RELIABILITY-002-result.json): corrected client passed invalidation, relock and post-recovery integrity |
| Ordinary client | [TRANSMIT-ASCII-003](../tests/hardware/TRANSMIT-ASCII-003-result.json): Transmit 5.11.7 binary/ASCII integrity and five parallel transfers on its named artifact |
| Other features | [Testing index](TESTING.md): file management, confinement, timestamps/UTF-8, resume, cancellation, log levels and rotation, each tied to its tested artifact |

The latest WPA2 check covers connection and browsing, not a new upload/download
integrity run. The WEP download completed, but no independent host SHA-256 was
supplied. Two dash-prefixed listing requests returned 550 before successful
listing fallback in both runs; LIST arguments deliberately remain literal paths.

The WEP defect was in credential ownership: startup/reload erased INI keys before
later authentication read the WEP key. The fix retains private material until
authentication copies it, then erases it. A host regression follows actual INI
parsing, preparation, config erasure and delayed key submission. All earlier
failed ordering/key-slot experiments remain archived; they do not become passes
retroactively. [Source analysis and limits](WEP-NATIVE-ORDER.md).

## Remaining validation and limits

- A short hardware check of the latest release-mode binary remains unrecorded.
  The latest debug checks do not replace a release-mode or full regression run.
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
