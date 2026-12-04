# firmftp

A standalone Nintendo 3DS FTP server launched as a `.firm` payload through Luma3DS.
It initializes Wi-Fi directly, without Nintendo OS services. Hardware coverage
includes **Original 3DS XL and New 3DS XL**, launched through Luma3DS 13.4, with
TP-Link Omada EAP660 and controlled Raspberry Pi access points. Coverage differs
by model, security mode and build; see [support and limits](docs/RELEASE.md).

- IPv4 DHCP or manual address settings and passive FTP, with 1–32 configurable sessions (default four).
- Browse/download, upload/replace, rename/move, delete and create/remove directories; writes require a local UI unlock.
- Configurable SD export directory, including `sd:/` for the whole card.
- Persistent scanning/reconnection and responsive local shutdown.
- Matching LVGL screens: connection dashboard below, chronological logs above.
- Touch/button navigation, connection details and local server controls.
- Independently filtered display and optional bounded rotating SD logs.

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
   settings. An explicit SSID and Wi-Fi key
   bypass saved-network loading. See [saved networks](docs/SYSTEM-NETWORKS.md).
   In the commands below, `/Volumes/Depth` is an example macOS mount path; use
   your actual SD mount path.
   See [security modes](docs/CONFIGURATION.md#wi-fi-security-modes) for explicit
   WPA/WPA2 and WEP settings; saved profiles also support Open networks.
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
   See [discovery coverage](docs/NETWORK.md#local-network-discovery).
5. Select **Allow changes** on the Connect tab to unlock writes when enabled in the INI. Choose **Protect files** to re-lock new changes. Press START for safe shutdown.

The template defaults to the entire SD (`sd:/`) when `export_root` is omitted.
Set `export_root` to an existing directory to restrict the export.
Known sensitive roots produce a warning and remain allowed. Missing or ambiguous
roots fail closed. [FTP behavior and limitations](docs/FTP.md) explains supported
commands, path rules, upload completion and cancellation.

| Control | Action |
| --- | --- |
| START | Drain storage, close logs, unmount and power off |
| B | Close a dialog; does not stop the server |
| Allow changes / Protect files (Connect tab) | Unlock or re-lock configured writes; accepted operations finish safely; reconnect relocks writes |
| L / R | Previous / next tab; simultaneous L+R does nothing |
| SELECT | Switch D-pad focus between the dashboard and top-screen logs |
| D-pad, with dashboard focus | Move between controls in the indicated direction; up/down scrolls text |
| A, with dashboard focus | Activate the selected control; touch also works |
| Up/Down, with log focus | Scroll one display row; hold to repeat |
| Left / Right, with log focus | Page backward / return to live log |

Diagnostics is available on the Server tab, with a five-second cooldown.
Power off (or START) safely closes the service and shuts down; there is no
separate Stop action.

## Build and validation

`make doctor`, `make`, `make release`, `make test-host`, `make package` (debug), and
`make package-release` are the supported interface. The build wrapper uses the pinned devkitPro environment or
the existing `3dsfirmdev:latest` container. No build downloads private firmware.
See [build and test instructions](docs/TESTING.md).

Project-owned C/C++ uses the [maintenance style guide](docs/CODING_STYLE.md).
Run `make format` to apply it and `make check-format` to check for drift with
clang-format 23.1.7. These commands leave Python and upstream code untouched.

Wi-Fi, file management, Transmit interoperability, logging and network recovery
have scoped hardware coverage; see [support and limitations](docs/RELEASE.md).
[Maintenance](docs/MAINTENANCE.md) lists engineering follow-up and optional features.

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

The [connection dashboard guide](docs/INTERFACE.md) describes SELECT focus switching,
FTP password reveal, touch calibration and the interface ownership model.
