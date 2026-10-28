# Support and release guidance

firmftp is a working standalone FTP server for the documented 3DS XL/Luma3DS
setup. No public release has been published. Support below summarizes observed
coverage; it does not imply that every combination has been tested on every build.

## Supported configurations

| Area | Tested coverage | Limits |
| --- | --- | --- |
| Console and launcher | Original 3DS XL, Luma3DS 13.4; direct cold launch, shutdown and normal boot afterward | Other Old/New 3DS and 2DS models are unverified |
| Main network | TP-Link Omada EAP660, 2.4 GHz WPA2-CCMP on a WPA2/3 mixed SSID; DHCP, sustained transfers and AP-loss recovery | This is WPA2, not WPA3; no throughput or reconnect-time guarantee |
| Legacy networks | FreshTomato WPA1/TKIP and WPA1/AES connection and FTP traffic; WEP-128/open-system/slot 0 with explicit settings and static IPv4 | Router model/version was not recorded; legacy rekey, WPA2/TKIP, WEP-64/152, shared-key authentication, other WEP slots and WEP DHCP/reconnect are unverified |
| Firmware loading | NWM v11264 from SD and read-only NAND, with boot-initialized keys and with an explicit key file | The key-file test does not prove the file was necessary; other NWM/console variants are unverified |
| Saved networks | One saved WPA2 profile with paired DHCP; explicit INI override | Multiple-profile selection, saved static IP and saved WEP connectivity need hardware coverage |
| FTP/storage | Binary and ASCII integrity, resume, metadata, UTF-8 names, file management, overwrite, full-SD export, locks, cancellation and log rotation | Staged ASCII lacks a dedicated hardware check; FAT operations are not power-loss atomic |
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

A saved-profile scan selects the strongest compatible configured candidate. A
strongest candidate with wrong credentials can be retried repeatedly. Hidden
SSIDs absent from passive scanning are not discovered. See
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
