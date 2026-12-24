# firmftp

A standalone Nintendo 3DS FTP server launched as a `.firm` payload through Luma3DS.
It initializes Wi-Fi directly, without Nintendo OS services. Hardware coverage
includes **Original 3DS XL and New 3DS XL**, launched through Luma3DS 13.4, with
TP-Link Omada EAP660 and controlled Raspberry Pi access points. Coverage differs
by model, security mode and build; see [support and limits](docs/RELEASE.md).

| Connect | Transfers | Server |
| :---: | :---: | :---: |
| ![FTP address, port and Wi-Fi network](docs/screenshots/main-menu.png) | ![Progress and speed for two concurrent downloads](docs/screenshots/transfer-details.png) | ![Server details, diagnostics, time sync, updates and power controls](docs/screenshots/server-screen.png) |

<details>
<summary>Login details and QR codes</summary>

These examples use the public default login. Use the QR code on your own console to connect.

| Username | Password revealed |
| :---: | :---: |
| ![Login details with the password hidden](docs/screenshots/username.png) | ![Default password shown for 30 seconds](docs/screenshots/login-details.png) |
| **Address only** | **Address and login** |
| ![QR code for the FTP address and port](docs/screenshots/connect-qr.png) | ![QR code that also includes the default username and password](docs/screenshots/connect-qr-with-login.png) |

</details>

<details>
<summary>Settings, timezone map and keyboard</summary>

| General | FTP | Files |
| :---: | :---: | :---: |
| ![Brightness, timezone, screen timeout and performance boost](docs/screenshots/general-settings.png) | ![Login, discovery name, ports and session limit](docs/screenshots/ftp-settings.png) | ![Write protection and upload mode](docs/screenshots/file-settings.png) |
| **Logs** | **Timezone picker** | **On-screen keyboard** |
| ![Display and file log levels, history and rotation](docs/screenshots/log-settings.png) | ![World map with Los Angeles selected](docs/screenshots/timezone-picker.png) | ![Editing the discovery name with the QWERTY keyboard](docs/screenshots/on-screen-keyboard.png) |

</details>

- Optional 804 MHz ARM11 and L2 cache on New 3DS, New 3DS XL and New 2DS XL ([tested on New 3DS XL](docs/RELEASE.md#supported-configurations)).
- IPv4 DHCP or manual address settings and passive FTP, with 1–32 configurable sessions (default four).
- Browse/download, upload/replace/append, rename/move, delete and create/remove directories; write protection requires a local UI unlock by default.
- Server-side SHA-256 (`HASH` / `XSHA256`) to verify a file without downloading it again.
- Battery protection, on by default: new file changes lock at the 5% alarm until charging, and at 0% files are closed before the console powers off.
- Whole-SD file management; FTP `/` is always `sd:/`.
- Persistent scanning/reconnection and responsive local shutdown.
- Matching LVGL screens: connection dashboard below, chronological logs above.
- Touch/button navigation, connection details and local server controls.
- Live transfer speeds, progress and time estimates for binary downloads, and the four most recent file outcomes.
- Independently filtered display and optional bounded rotating SD logs.

This is a trusted-LAN tool: FTP passwords and data travel unencrypted, and the
default login is public. Use it only on a private network you control; do not
expose it to the Internet or run it on public Wi-Fi. It never
writes NAND or changes the bootloader. Manual software updates replace only the
verified SD payload from which firmftp was launched.
Uploads stage new contents before publication by default; optional direct mode
writes the destination in place and retains interrupted data for resume. Open objects are locked;
removing a directory requires it to be empty. The focused file-management check passed on the documented console.

The **Settings** tab groups General, FTP, Files and Logs controls: brightness, log
levels, login details, discovery name, FTP control/passive ports, file logging on/off, size per log
file and retained-file count, write protection, upload mode, the two battery options, session limit, IANA timezone, log history size and the log color theme. Brightness, log levels and the theme preview immediately; keyboard
edits are staged until **Save settings**. Saved credentials apply to new logins.
Saving FTP endpoint/session changes restarts only FTP after confirmation; connected
clients are disconnected. Protection, upload mode, timezone, file logging, rotation
and scrollback size apply on Save. On Transfers, tap a connection or select it
with Up/Down and press A to disconnect just that client after confirmation.

**Connect → Login details → QR code** shares the FTP address and port.
**Show password → QR with login** includes credentials. Treat that code like
the password itself, including any scan history on the receiving device.

Brightness is saved as a 0.0–1.0 fraction and uses read-only console calibration from NAND, with a limited fallback
when calibration is unavailable. See [settings and brightness](docs/CONFIGURATION.md#settings-menu-and-brightness).

On New 3DS, New 3DS XL and New 2DS XL, **Settings → General → Performance boost**
switches between 804 MHz with L2 (default) and 268 MHz without L2. Choose
**Save settings** to apply it without restarting FTP or the console. Original
models hide the switch and preserve the setting on the card.

**FTP stays running with the lid closed or the screens dark.** After five minutes
without touch or button input, both backlights switch off. They dim for the last
15 seconds. Open the lid, tap the screen or press a button to wake them. Release
the wake input before using the controls. Tap **Settings → General → Screen off**
to cycle through delays or choose **Never**, then **Save settings** to keep it.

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
2. The settings file is optional. With only the FIRM on SD, saved NAND networks
   are used and FTP starts at `firmftp.local:21` with login `root` / `alpine`,
   writes protected, staged uploads and UTC display. **Save settings** creates
   `sd:/3ds/firmftp/firmftp.ini`; credentials can be changed in Settings.
   Alternatively, copy/edit [config/firmftp.ini](config/firmftp.ini). Existing
   files are validated; invalid or unreadable settings do not fall back.
   See [configuration](docs/CONFIGURATION.md).
   Omit or leave `ssid` empty to use saved system networks and their paired IP
   settings. An explicit SSID and Wi-Fi key
   bypass saved-network loading. See [saved networks](docs/SYSTEM-NETWORKS.md).
   In the commands below, `/Volumes/Depth` is an example macOS mount path; use
   your actual SD mount path.
   See [security modes](docs/CONFIGURATION.md#wi-fi-security-modes) for explicit
   WPA/WPA2 and WEP settings; saved profiles also support Open networks.
   Existing legacy settings can be migrated with
   `python3 tools/firmftp_config.py --sd-root /Volumes/Depth`.
3. Build/package, then deploy the resulting bundle. The first build fetches
   checksum-pinned IANA timezone data/code; later builds use the verified cache.
   The FIRM embeds the database used by the timezone picker; no separate SD
   timezone files are required:

   ```sh
   make package
   # Use --reuse-config when the card already has your private INI.
   python3 tools/prepare_sd.py --bundle dist/<build-id> --sd-root /Volumes/Depth --reuse-config
   ```

4. Eject normally, launch the payload through Luma, and wait for the displayed
   FTP address. Connect using passive FTP and your configured credentials
   (or `root` / `alpine` with the defaults).
   With mDNS-capable clients, use `firmftp.local` (default port 21), or set
   `mdns_hostname` in the INI to choose another name. Empty disables discovery.
   See [discovery coverage](docs/NETWORK.md#local-network-discovery).
5. Select **Allow changes** on the Connect tab to unlock writes when enabled in the INI. Choose **Protect files** to re-lock new changes. Choose **Power off** on the Server tab for safe shutdown; unsaved settings prompt to save or discard.
   If transfers are active, choose **Cancel** to let them finish or confirm
   **Stop transfers and power off** to interrupt them and close files safely.

FTP always exposes the whole SD card. Old `export_root` entries are ignored.
Write protection is on by default; disabling it in Settings allows authenticated
clients to change files without a local unlock after saving.
[FTP behavior and limitations](docs/FTP.md) explains path rules, upload
completion and cancellation.

| Control | Action |
| --- | --- |
| Power off (Server tab) | Drain storage, close logs, unmount and power off |
| Press and release POWER | Open shutdown confirmation. Active transfers trigger a cancellation warning. Press B to keep serving. |
| B | Backspace in keyboard editors; otherwise close a dialog or go back one submenu |
| Allow changes / Protect files (Connect tab) | Unlock or re-lock configured writes; accepted operations finish safely; reconnect relocks writes when protection is on |
| L / R | Previous / next tab; simultaneous L+R does nothing |
| HOME | Save both screens to one PNG in `sd:/3ds/firmftp/screenshots/` |
| START | Accept a valid keyboard entry (Done) |
| SELECT | Cancel a keyboard entry; otherwise switch D-pad focus between the dashboard and top-screen logs |
| D-pad, with dashboard focus | Move between controls in the indicated direction; Left/Right turns the pages of Server details |
| A, with dashboard focus | Activate the selected control; touch also works |
| Up/Down, with log focus | Scroll one display row; hold to repeat |
| Left / Right, with log focus | Page backward / return to live log |

**Release POWER promptly.** Holding it for about three seconds starts a forced
shutdown that Cancel cannot stop. firmftp tries to flush and close files before
power is cut. Use **Server → Power off** for a normal shutdown.

**Leave the SD card inserted until the console is off.** Removing it stops
FTP and Wi-Fi. The warning only offers **Power off**. Recent writes may be
incomplete. Check the card for errors on a computer before using it again.

Screenshots are readable over FTP even with writes locked. HOME asks before
saving a revealed password, login QR code or password editor. See
[screenshots](docs/INTERFACE.md#screenshots) for details.

Diagnostics is available on the Server tab, with a five-second cooldown.
**Check for updates** checks stable GitHub releases on request and asks before
installing into the loader-provided SD path. Nothing checks or updates
automatically. See [software updates](docs/UPDATES.md) for requirements and recovery.
In keyboard editors, START accepts a valid entry, B backspaces at the cursor,
and SELECT cancels without switching to the logs. START has no action outside
keyboard editors.
Power off safely closes the service and shuts down; there is no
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
File logs preserve UTF-8. The selected IANA timezone converts local FAT timestamps
to/from UTC with daylight-saving changes; `timezone_offset_minutes` is the legacy
fixed-offset fallback. **Server → Sync time** sets the UTC clock from Cloudflare or the NTP Pool, whichever you choose; the operation reports its result without interrupting FTP.
See [FTP behavior](docs/FTP.md) and [configuration](docs/CONFIGURATION.md).

The [connection dashboard guide](docs/INTERFACE.md) describes SELECT focus switching,
FTP password reveal, touch calibration and the interface ownership model.

Release maintainers can publish verified assets by pushing a version tag; see
[tagged releases](docs/RELEASE.md#tagged-github-releases).
