# firmftp

A standalone Nintendo 3DS FTP server launched as a `.firm` payload through Luma3DS.
It initializes Wi-Fi directly, without Nintendo OS services. Tested on one
**3DS XL with Luma3DS 13.4**, using **TP-Link Omada EAP660** access points in
WPA2/WPA3 mixed mode; the console uses **2.4 GHz WPA2-Personal/CCMP**.

- IPv4 DHCP or manual address settings and passive FTP, with 1–32 configurable sessions (default four).
- Browse/download, upload/replace, rename/move, delete and create/remove directories; writes require a local X unlock.
- Configurable SD export directory, including `sd:/` for the whole card.
- Persistent scanning/reconnection and responsive local shutdown.
- Filtered chronological logs on the top screen; optional bounded rotating SD logs.

This is a trusted-LAN tool: FTP passwords and data travel unencrypted. It never
installs firmware, writes NAND, replaces `boot.firm`, or changes the bootloader.
Uploads stage new contents before publication by default; optional direct mode
writes the destination in place and retains interrupted data for resume. Open objects are locked;
removing a directory requires it to be empty. The focused file-management check passed on the documented console.

## Setup and use

For a source checkout, initialize the pinned dependencies first:

```sh
git submodule update --init --recursive
make deps
```

Cloning with `--recurse-submodules` also initializes them. Builds prepare and
validate the selected library copies offline; see [dependencies](docs/DEPENDENCIES.md).

1. Wi-Fi firmware loads from the installed NWM title on NAND. Existing SD blob sets take precedence. The optional
   `nand_keys_path` defaults to `sd:/gm9/out/aeskeydb.bin`; see
   [firmware loading and overrides](docs/FIRMWARE.md). Firmware and keys are not
   included in builds.
2. Fill in [config/firmftp.ini](config/firmftp.ini) locally and place it at
   `sd:/3ds/firmftp/firmftp.ini`. See [configuration](docs/CONFIGURATION.md).
   Omit or leave `ssid` empty to use saved system networks and their paired IP
   settings (scoped three-profile fallback and explicit override checks passed). An explicit SSID and Wi-Fi key
   bypass saved-network loading. See [saved networks](docs/SYSTEM-NETWORKS.md).
   In the commands below, `/Volumes/Depth` is an example macOS mount path; use
   your actual SD mount path.
   WPA1/TKIP, WPA1/AES and explicit WEP-128/open-system/slot 0/static IPv4 have
   scoped connection/FTP hardware passes; see [security evidence](docs/WPA-SUPPLICANT.md).
   Existing legacy settings can be migrated with
   `python3 tools/firmftp_config.py --sd-root /Volumes/Depth`.
3. Build/package, then deploy the resulting bundle:

   ```sh
   make package
   python3 tools/prepare_sd.py --bundle dist/<build-id> --sd-root /Volumes/Depth --reuse-config
   ```

4. Eject normally, launch the payload through Luma, and wait for the displayed
   FTP address. Connect using passive FTP and your configured credentials.
   With mDNS-capable clients, use `firmftp.local` (default port 2121), or set
   `mdns_hostname` in the INI to choose another name. Empty disables discovery.
   Initial mDNS resolution, FTP discovery and Transmit connection/download by
   hostname passed on the documented console/AP.
   See [discovery coverage](docs/NETWORK.md#local-network-discovery).
5. Press X to unlock writes when enabled in the INI. Press START for safe shutdown.

Default FTP root is `sd:/ftp/`. Select `export_root=sd:/` to expose the entire SD.
Known sensitive roots produce a warning and remain allowed. Missing or ambiguous
roots fail closed. [FTP behavior and limitations](docs/FTP.md) explains supported
commands, path rules, upload completion and cancellation.

| Control | Action |
| --- | --- |
| START | Drain storage, close logs, unmount and power off |
| B | Stop service for inspection |
| X | Unlock configured writes while serving; reconnect relocks writes |
| L+R | Detailed diagnostic snapshot; release/repress, five-second cooldown |
| Up/Down | Scroll one display row; hold to repeat |
| Left / Right | Page backward / return to live log |

## Build and validation

`make doctor`, `make`, `make release`, `make test-host`, `make package` (debug), and
`make package-release` are the supported interface. The build wrapper uses the pinned devkitPro environment or
the existing `3dsfirmdev:latest` container. No build downloads private firmware.
See [build and test instructions](docs/TESTING.md).

Project-owned C/C++ uses the [maintenance style guide](docs/CODING_STYLE.md).
Run `make format` to apply it and `make check-format` to check for drift with
clang-format 23.1.3. These commands leave Python and upstream code untouched.

The documented setup is an original 3DS XL with Luma3DS 13.4. Wi-Fi, file
management, Transmit interoperability, logging and network recovery have hardware
coverage; see [support and limitations](docs/RELEASE.md). Other console models and
network combinations remain unverified. [Maintenance](docs/MAINTENANCE.md) lists
engineering follow-up and optional features.

The [documentation index](docs/INDEX.md) links current user and implementation
guides. The project is GPL-3.0-only with component notices retained; see
[source provenance and licenses](docs/REFERENCES.md).

Client compatibility includes binary resume, MLSD/MLST/MDTM/MFMT, and UTF-8 paths
up to 1,023 bytes with FAT long filename support. Direct uploads retain partial
files for resume across reboot; staged uploads remain the default. ASCII transfers
use LF on SD and NVT CRLF/CR-NUL on the wire; SIZE and resume remain binary-only.
File logs preserve UTF-8. `timezone_offset_minutes` converts local FAT timestamps
to/from UTC; raw RTC UTC synchronization is supplied independently.
See [FTP behavior](docs/FTP.md) and [configuration](docs/CONFIGURATION.md).
