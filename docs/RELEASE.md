# Release candidate

This candidate consolidates the working standalone FTP server and its evidence.
It is not a universal compatibility claim or a final accepted release. No new
native feature is introduced by the release cleanup. Exact artifact identities,
compiler versions and file hashes are supplied in each bundle's `manifest.json`
and `SHA256SUMS`; `TEST_REQUEST.md` identifies that bundle's hardware handoff.


Current candidate: **`firmftp-release-5c794d7df4c4`**, 389120 bytes, FIRM SHA-256
`6bee7450d784c0e09d2a1c706fecebd5f52f10aebdba70e7d35cfb82b6c8dba2`.
Matching debug build: `firmftp-debug-5c794d7df4c4`, 406528 bytes, SHA-256
`fbc4f90e2cfb15e6231a769cef65ea4b45eca51843f3861bbefc13cc58ecf7f4`.
Both are BUILD_VERIFIED. Release passed the focused
[NAMING-001 hardware check](../tests/hardware/NAMING-001-result.json); the matching
debug binary remains HARDWARE_PENDING. Host checks passed 28 C sanitizer runs and
177 Python tests. [Build evidence](../tests/hardware/NAMING-001-build.json).
The source now uses subsystem names and pinned dependency submodules; legacy
formats and archived evidence remain compatible.

## Supported behavior

- Native `.firm` boot via Luma3DS, user-provided validated Wi-Fi firmware from SD,
  WPA2-Personal/CCMP on 2.4 GHz, IPv4 DHCP and persistent reconnection.
- Passive FTP (`PASV`/`EPSV`), configurable 1–32 sessions, browsing and full file
  management, binary and ASCII transfers, binary resume, UTF-8 names and
  machine-readable listings/timestamps. [Exact command contract](FTP.md).
- Configurable export root, including the whole SD. Sensitive roots warn;
  missing or ambiguous roots fail closed. Default root remains `sd:/ftp/`.
- Writes off by default, requiring configuration and local X unlock. Reconnect
  relocks writes. Staged uploads are the default; optional direct mode retains
  partial destination files for ordinary resume, including across reboot.
- Bounded chronological screen history, independent display/file log thresholds,
  rotating file logs, periodic synchronization and immediate error sync. START
  drains storage and powers off; L+R produces detailed diagnostics.

## Hardware evidence and limits

| Claim | Evidence |
| --- | --- |
| Tested setup | One 3DS XL, Luma3DS 13.4, two TP-Link Omada EAP660 APs, mixed WPA2/3 SSID negotiated as WPA2-CCMP |
| Known-good debug identity | `firmftp-debug-b7166b1b6a07`; 406528 bytes; SHA-256 `229e829e9cd62babb576d4d4777e26239300dc361e0ee839c029ca690a3cd883` |
| Refactored release check | [NAMING-001](../tests/hardware/NAMING-001-result.json): three concurrent binary/ASCII jobs, group rekey, SD sentinel readback and service shutdown on `5c794d7df4c4`; ordinary-client browsing not separately confirmed |
| Earlier release-mode smoke check | [RELEASE-CHECK-001](../tests/hardware/RELEASE-CHECK-001-result.json): three binary/ASCII jobs, ordinary-client browsing, SD sentinel readback and orderly shutdown on `firmftp-release-63abf930fc76` |
| 30-minute mixed transfers | [RELIABILITY-001](../tests/hardware/RELIABILITY-001-result.json): 1813.146 seconds, 246 checked jobs, six GTK updates during soak; combined procedure subsequently failed at passive stale-socket check |
| Recovery and integrity | [RELIABILITY-002](../tests/hardware/RELIABILITY-002-result.json): corrected client passed fresh login, old-session invalidation, write relock and binary/ASCII transfers; readiness restored after 69.535 seconds |
| Ordinary client | [TRANSMIT-ASCII-003](../tests/hardware/TRANSMIT-ASCII-003-result.json): Transmit 5.11.7 binary/ASCII integrity and five parallel transfers on its named artifact |
| Independent log levels | [LOG-LEVELS-001](../tests/hardware/LOG-LEVELS-001-result.json): native DEBUG file records and exit details with INFO display configuration |
| Earlier focused features | [Testing index](TESTING.md): file management, root confinement, timestamps/UTF-8, resume, cancellation and log rotation, each tied to its tested artifact |

The naming refactor preserves native runtime logic, with subsystem names and
updated diagnostic labels. Earlier rebuilt artifacts had new identities because host tooling and README are part of
the source digest. Release mode uses LTO/NDEBUG and debug mode includes additional
runtime checks; compilation alone does not establish a release-mode hardware pass.
The release artifact passed its short smoke check. The original ten explicitly recorded
cold launches/unchanged normal-boot target remains open; accumulate it through use.
No new 30-minute soak or AP outage is requested for this cleanup.

A DHCP address change is normal recovery, not a separate acceptance gate. Old
sessions are closed and service uses the current valid interface address. Clients
must use that address. If an old address becomes unreachable, the host runner's
stale-socket timeout cannot establish whether server-side invalidation occurred.

Staged ASCII is covered on the host but not yet by a dedicated hardware run.
Other console models, APs and firmware profiles remain unverified. All failure
records remain in the evidence archive; a later pass does not erase an earlier
failure. The SD may have individual slow filesystem operations; the recovery
retry recorded a maximum of 666 ms before loss. No throughput or latency guarantee
is made. FAT operations are not power-loss atomic. FTP is unencrypted and intended
for a trusted LAN. [Operational limits](FTP.md).

WPA/TKIP, WEP, WPA3, IPv6, active FTP, FTPS/SFTP, enterprise Wi-Fi and AP mode are
not implemented by this native adapter. Automatic NAND firmware extraction remains
secondary and is not exposed through the server.

## Build, bundle and upgrade

```sh
make doctor
make test-host
make
make release
python3 tools/package.py --mode debug
python3 tools/package.py --mode release
```

Run native builds sequentially because intermediates are shared. `make package`
and `make package-release` rebuild/test/package their respective modes. To package
an already verified pair without rebuilding, use the Python commands above.

Each immutable bundle includes the FIRM, ELF/map/listing artifacts, complete
corresponding source and patch, notices, exact dependency/tool identities, public
blank configuration, client/deployment tools, current guides and sanitized
hardware evidence. No Wi-Fi blobs, private configuration or packet captures are
included. Evidence is accessible directly and inside `source.tar`.
For source-code links in the developer guides and log audit, extract `source.tar`
and open the guides under `source/docs/`; that tree preserves repository paths.

For an existing installation, retain `firmftp.ini` and the validated firmware.
There is no configuration migration or new required key. Use the artifact-specific
handoff and `--reuse-config --keep-old` for the first candidate check, preserving
b7166b1b6a07 as rollback. A fresh installation starts from the blank public template
with writes disabled. [Setup](../README.md), [configuration](CONFIGURATION.md),
[build/deployment details](TESTING.md).

The original candidate was built before baseline commit `31e3b51`; its immutable
manifests honestly retain `UNBORN` and the dirty source patch/digest. Current
source uses Git and pinned submodules, with local patches retained in the main
repository. This does not retroactively change the tested artifact identity or
create a published release. See [dependency maintenance](DEPENDENCIES.md).
