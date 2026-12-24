# Configuration

The optional runtime INI is `sd:/3ds/firmftp/firmftp.ini`. If the file or its
parent directory is absent, startup and reconnect use built-in defaults:
NAND firmware and saved networks (including their paired IP settings), FTP at
`firmftp.local:21`, username `root`, password `alpine`, passive ports
50010–50073, four sessions, protected writes and staged uploads. Brightness is
0.4, display/file thresholds are INFO, file logging is off, history is 192 KiB,
and local time defaults to UTC. Other optional values match the public
[template](../config/firmftp.ini). No file is written just by starting the app.
An existing empty, invalid, or unreadable file still fails visibly; only an
absent file selects defaults. Required fields below remain required in an
explicit file. Change credentials and preferences in Settings; Save creates
an INI and subsequent boots use it. The complete commented
[firmftp.ini.defaults reference](../config/firmftp.ini.defaults) lists every
setting, accepted values, omission defaults and required/template values. It is
reference-only, not a loadable configuration. Firmware remains a separate runtime input.

INI syntax is `key=value`, without sections, quoting, escapes or inline comments.
Blank lines and lines beginning `#` are ignored. Spaces in values are literal.
LF and CRLF are accepted. Maximum file size is 1536 bytes; each line is at most
127 bytes. Unknown/duplicate keys, missing required values and invalid bounds
fail visibly before serving. The Connect tab shows the one-based line for
errors detected while reading an individual setting, counting blank lines and
comments. Errors found during grouped validation identify the relevant settings
instead. The message never echoes the line, key name or supplied value.
Host/native parity tests combine maximum-length fields, both SSID encodings,
saved-network fallback, reordered settings and the exact file-size limit. These
valid combinations fit the existing bounded Wi-Fi/FTP text adapters; those
adapters are not used when decoding the saved NAND profiles.

| Setting | Default / requirement |
| --- | --- |
| `brightness` | `0.4`; normalized 0.0–1.0 mapped over the calibrated model range |
| `new3ds_boost` | `1` (default) selects 804 MHz and L2. `0` selects 268 MHz with L2 off. New 3DS, New 3DS XL and New 2DS XL only. Applies after INI loading and on successful Save, without an FTP restart. Original models preserve the value and ignore it. |
| `screen_timeout_seconds` | `300` by default. Choose `0` (never), `30`, `60`, `120`, `300` or `600`. |
| `low_battery_lock` | `1` (default): at the console's 5% battery alarm, refuse new FTP file changes until charging starts. `0` disables it. Applies on Save. See [battery protection](#battery-protection). |
| `critical_battery_drain` | `1` (default): at the 0% battery alarm, stop serving, close and sync accepted storage work, then power off. `0` disables it. Applies on Save. |
| `backlight` | Legacy nits (16–142); used only without `brightness`; migrated on GUI Save |
| `schema` | Required: `firmftp-v1` |
| `export_root` | Obsolete; ignored. FTP always exposes `sd:/` |
| `firmware_profile` | `ar6014-nwm-11264` (only supported profile) |
| `nand_keys_path` | `sd:/gm9/out/aeskeydb.bin`; optional SD AES key database for NAND loading; see [firmware](FIRMWARE.md) |
| `ssid` | Empty/omitted: saved NAND networks; otherwise 1–32 UTF-8 bytes |
| `wifi_security` | `wpa2-aes`; also `wpa-tkip`, `wpa-aes`, `wpa2-tkip`, `wep` |
| `wifi_wep_key_hex` | WEP only; 10, 26 or 32 hex digits, instead of a WPA credential |
| `wifi_wep_key_index` | WEP only; transmit slot 0–3, default 0 |
| `wifi_wep_auth` | WEP only; `open` (default) or `shared` |
| `wifi_passphrase` | 8–63 printable ASCII characters; derived on console |
| `wifi_pmk` | Alternative to passphrase: exactly 64 hex digits |
| `ip_mode` | `dhcp`; `static` uses the manual IPv4 fields below |
| `ip_address` / `ip_netmask` | Required with `ip_mode=static`; dotted-decimal IPv4 address and contiguous netmask |
| `ip_gateway` | Static mode only; optional, defaults to `0.0.0.0` (local subnet only) |
| `mdns_hostname` | `firmftp`; empty disables mDNS/DNS-SD; otherwise 1–63 ASCII letters/digits/hyphens, no leading/trailing hyphen or `.local` suffix |
| `mode` | Required; `ftp` for normal use, `memory` for the finite diagnostic |
| `username` / `password` | Required nonempty FTP credentials, up to 32 / 64 characters |
| `port` | Template 21; 1–65535 |
| `passive_first` / `passive_last` | Template 50010 / 50073; 1–65535, ordered, at most 256 ports and enough for max_sessions |
| `max_sessions` | Template 4; 1–32 |
| `upload_mode` | `staged` when omitted; `direct` retains partial files for resume but overwrites in place; see [FTP](FTP.md) |
| `write_protect` | 1: local unlock/re-lock; 0: authenticated writes always allowed |
| `allow_writes` | Legacy fallback only: 0 disables writes; 1 permits local unlock |
| `timezone` | Empty; IANA zone name selected in Settings, e.g. `America/Los_Angeles`; overrides the fixed offset |
| `timezone_offset_minutes` | Legacy fallback: 0; fixed minutes east of UTC, -840 through 840, used only without a named timezone |
| `log_level` | `info`; shared fallback for both outputs: `error`, `warn`, `info`, `debug` |
| `log_display_level` | Inherits `log_level`; overrides the screen threshold independently of INI order |
| `log_file_level` | Inherits `log_level`; overrides the file threshold independently of INI order; does not enable file logging |
| `log_file` | 0; set 1 for SD logging, independent of FTP write unlock |
| `log_scrollback_bytes` | 196608; 1650–8388608 bytes |
| `log_theme` | `system`; colors of the top-screen log: `system`, `solarized-light`, `solarized-dark`, `gruvbox-dark`, `dracula`, `nord`, `catppuccin-mocha`, `tokyo-night`, `atom-one-dark` or `rose-pine`. Any other value is an error. Log files are not affected |
| `log_file_max_bytes` | 1048576; 4096–16777216 bytes per rotating file, including header |
| `log_keep_files` | 8; 1–32 files total, including the active file |

`mdns_hostname=bedroom-3ds` makes the listening FTP server discoverable as
`bedroom-3ds.local` on the configured `port`, including when using saved networks.
Names must be unique on the local link. A conflict produces a warning and leaves
FTP available by IP; change the name and reconnect/restart to try again.
See [network discovery](NETWORK.md#local-network-discovery) for client setup and limits.

With an explicit nonempty SSID, specify exactly one Wi-Fi credential form. `scan_ssid_hex` remains an alternative
to `ssid` for arbitrary SSID bytes; never specify both. `allow_log_write` remains
an alias for `log_file`; specifying both is invalid. File log size/count settings
are optional, so existing unified INIs receive the new rotation defaults.

## Hidden networks

Hidden networks need no extra INI setting: enter the exact SSID and credentials
normally, or leave `ssid` empty to use the console's saved connections. Discovery
sends directed probes for configured names, then validates the returned SSID and
security before association. It never guesses an SSID from an anonymous beacon.
Configured names are sent over the air in probe requests, but are not logged.

The INI supports one explicit SSID, not a list. System Settings has three slots;
the reader also understands their WPS-related secondary records. Discovery covers
all enabled saved records before applying security/signal/failure priority.
Hidden saved WPA2, WEP-128 and Open profiles have scoped release hardware coverage
on New 3DS XL, including fallback. Hidden WPA1 or TKIP profiles and explicit-INI
hidden profiles remain unverified; see
[saved-network coverage](SYSTEM-NETWORKS.md#hardware-coverage).

## Wi-Fi security modes

To change the existing SD configuration using local prompts, run from the
repository root:

```sh
python3 tools/configure_wifi.py --sd-root /Volumes/Depth
```

Select a security mode, enter the network name and repeat the hidden key/password.
Alternatively select the mode with `--security wpa-tkip`, `wpa-aes`, `wep`,
`wpa2-aes` or `wpa2-tkip`. Credentials are not command-line arguments. WEP accepts
literal ASCII keys (5/13/16 characters) or hex keys (10/26/32 digits); WEP-128
requires 13 characters or 26 digits. An AP's vendor-specific WEP passphrase
generator is not supported: use its resulting key.

The helper replaces the Wi-Fi fields, removes incompatible prior credentials,
and preserves other settings/comments, including current IPv4 settings.
Use `--dhcp` to clear static settings when changing to a different LAN that uses
DHCP. It validates the complete INI and syncs/verifies a temporary file before
replacement, refuses concurrent edits, and creates no persistent credential
backup. Existing FTP credentials must already be valid. Eject normally afterward.
The helper targets the current unified INI schema; restart the payload to apply
changed settings. A configuration-only change does not require a new FIRM.

Existing INIs keep WPA2-Personal/AES. Select other modes explicitly with
`wifi_security`; WPA1 and WEP are legacy security modes. WPA uses the existing
passphrase or PMK field. Both AP pairwise and group ciphers must match the selected
AES or TKIP mode; mixed AES-pairwise/TKIP-group is not selected automatically.

For WEP, remove the WPA credential and set `wifi_security=wep` plus
`wifi_wep_key_hex`. The default key slot is 0 (often shown as key 1 by APs).
Choose `wifi_wep_auth=shared` only when required by that AP; the default `open`
means open-system authentication **with WEP encryption**, not an unencrypted AP.
Only the configured WEP key is installed and used for transmission/reception;
empty slots are omitted, matching native NWM. The AP's other keys are not loaded.
Explicit INI WEP-128 with open-system authentication, slot 0 and static IPv4
has passed initial connection, FTP listings and download on the test console. See
[WEP setup and evidence](WPA-SUPPLICANT.md).
Saved WEP uses decoded keys from NAND, slot 0 and open-system authentication.
Saved WEP-128 has also passed DHCP, fallback and recovery checks on New 3DS XL.
Use explicit INI settings for shared authentication or another slot.

WPA1/TKIP and WPA1/AES have passed initial connection and FTP traffic on the
test console. WPA2/TKIP, other WEP configurations and legacy rekey remain
hardware-pending. See
[security integration](WPA-SUPPLICANT.md). WEP has no WPA handshake to confirm a
key; a wrong WEP key may associate and then time out obtaining an IP address.

## Saved system networks

Omit `ssid` (and `scan_ssid_hex`), or leave the chosen representation empty, to
read the console's saved Wi-Fi connections from NAND. No extra setting is needed.
Unfailed compatible profiles rank WPA2, then WPA, then WEP, then Open; signal strength
breaks ties within each tier, followed by saved-slot order. Failed connection
attempts demote that profile below unfailed profiles; failed profiles rotate
oldest-first until one reaches service. Each network carries its own credentials
and DHCP/static address, netmask and gateway. Open is supported only via saved
profiles, not as an explicit INI `wifi_security` value. Enabled WPA/WPA2-Personal AES/TKIP, WEP and Open records are supported;
unsupported/invalid records are skipped, never downgraded. No supported records
or an unreadable save causes a visible error. Valid profiles whose APs are absent
continue scanning until a network appears or the operator exits.

**Without an explicit SSID, all INI Wi-Fi security/key options and `ip_mode`, `ip_address`,
`ip_netmask`, `ip_gateway` values are ignored**, including incomplete or invalid
IP values. Syntax/size/duplicate-key rules still apply. They never supplement a
saved profile. Saved DNS/proxy/MTU settings are not applied. NTP lookup uses DHCP
DNS or its documented public-resolver fallback; the interface retains its normal MTU.

A nonempty SSID selects only that INI network and bypasses system-network reads,
even when that AP is absent or its credentials are wrong. It may independently
load radio firmware from NAND if no SD firmware override exists.
Saved networks use the same optional `nand_keys_path` as NAND firmware loading.
See [saved-network implementation and limits](SYSTEM-NETWORKS.md).

## Manual IPv4

For an explicit INI SSID, DHCP remains the default when `ip_mode` is omitted. To use a fixed address:

```ini
ip_mode=static
ip_address=192.168.1.50
ip_netmask=255.255.255.0
ip_gateway=192.168.1.1
```

Choose an unused address appropriate to your LAN, reserved for this console or
outside the DHCP server's allocation pool. The address and mask are required.
Omitting `ip_gateway` is equivalent to `ip_gateway=0.0.0.0`: only hosts on the
local subnet are reachable. A nonzero gateway must be a different usable host
in that subnet. No DNS setting is needed for the FTP server.

Addresses use exactly four decimal octets, without leading zeroes. Masks must be
contiguous `/1` through `/30`; point-to-point `/31`, host-only `/32`, zero masks,
network/broadcast host addresses, loopback and multicast/reserved addresses are
rejected. Static fields in DHCP mode are rejected rather than silently ignored.
The native parser and deployment validator enforce the same rules.

After Wi-Fi authentication, lwIP probes the chosen address for conflicts before
FTP starts. Static mode sends no DHCP requests and never falls back to DHCP.
A detected conflict that requires giving up the address stops old sessions and
logs a warning; normal recovery retries until the address becomes available or
the user exits. Reconnection reloads and reapplies the configured mode, address,
mask and gateway. The ready message and PASV responses use the current address.

## SD sharing

FTP `/` always maps to `sd:/`, including configuration, logs and payloads.
The obsolete `export_root` key is accepted but ignored, regardless of its value;
duplicate keys still fail validation. Saving GUI settings removes that key.
No other volume or virtual filesystem is exposed. Per-operation path validation,
FAT alias checks and file/ancestor locking remain in place.

`write_protect=1` enables local **Allow changes** / **Protect files** controls;
startup and recovery lock new writes. `write_protect=0` allows authenticated
writes immediately, including after reconnection; the local write button is
disabled. Accepted mutations retain authorization through cleanup in either mode.
The template uses protection on. Without the new key, legacy `allow_writes`
retains its old semantics (omitted/0: read only; 1: local unlock). An explicit
`write_protect` overrides that legacy gate regardless of INI ordering. GUI Save
replaces `allow_writes` with the selected protection policy; a legacy read-only
configuration initially selects protection on. Saving protection off immediately
allows new writes; saving a change to protection on locks them. Saving unrelated
settings preserves the current local unlock. Accepted operations retain their
authorization through completion or cleanup.

## Battery protection

FAT updates are not power-loss atomic, so two options, both on by default,
stop work before the battery is exhausted. They act only while the console
is not charging and follow the MCU's low-battery interrupt, which fires as
the level falls through about 10, 5 and 0 percent. The level read after an
interrupt selects the nearest threshold: pinned libn3ds documents 10/5/0
and GBATEK 11/6/1, so no exact value is required. The 10% alarm only shows
the existing **Low battery** warning.

`low_battery_lock=1` refuses new uploads, deletes, renames, directory changes
and timestamp edits from the 5% alarm onward, under either `write_protect`
setting. Operations that were already accepted keep their authorization and
finish normally; downloads, listings and hashes are unaffected. **Allow
changes** shows **Charge to unlock** and is unavailable. The lock also applies
when discharging starts at 5% or below, at launch or when the charger is
removed, because no interrupt reports a threshold that was already crossed.
Charging releases the lock: with `write_protect=0` writes resume at once, and
with `write_protect=1` choose **Allow changes** again, as after network
recovery. The lock covers FTP changes only; Settings Save, screenshots, file
logging and software updates keep their own rules.

`critical_battery_drain=1` treats the 0% alarm like a held POWER button.
firmftp stops accepting work, closes sockets, lets the one accepted SD
operation finish, closes and syncs open files and the log, and powers off
without a prompt or a diagnostic dump. Interrupted transfers are cleaned up
exactly as after a held POWER button; see
[emergency cleanup](ARCHITECTURE.md#persistent-lifecycle). Only the interrupt
triggers this; a polled level never powers the
console off, and an alarm whose level cannot be read locks writes but does
not shut down.

Both options are in **Settings → Files** as **Lock at 5%** and **Power off at
0%** and apply on Save. If the interrupt cannot be enabled at startup, a
warning is logged; the lock can then still apply when discharging begins at
5% or below, but no alarm arrives, so nothing powers the console off. These
paths have host coverage; the interrupt and its thresholds have not yet been
observed on hardware.

## Reload and compatibility

Network recovery reloads INI Wi-Fi/FTP settings and reapplies write protection. Saved profiles
and their failure order are cached privately during rescans; each scan applies
the security/failure priority and selects the paired IP settings. Switching to an
explicit SSID clears that cache. A full radio restart preserves the cache and
retry order. Logging allocation,
filter and rotation limits are selected once at boot. Restart to change logging.
Older payloads may reject new INI keys or require the fixed sd:/ftp/ root; restore
the matching private INI before rollback. The migration tool preserves old files
and validates an existing unified file without overwriting it.

Keep private settings outside the source tree. [Logging](LOGGING.md) describes
retention and the distinction between screen history and file output.

## Clock and FAT timestamps

Choose **Settings → General → Timezone** and browse regions/subregions to a city,
then choose **Save settings**. `timezone=America/Los_Angeles`, for example, uses the
selected location's rules for the header clock and FAT/FTP conversions, including
automatic daylight-saving changes. The matching database is embedded in the FIRM; no SD zoneinfo files are needed.
Invalid embedded data stops startup with `FAIL TIMEZONE`.
No files are rewritten merely by changing timezone.

Empty/omitted `timezone` retains the legacy `timezone_offset_minutes` behavior:
fixed minutes east of UTC, -840 through 840, default 0. Existing INIs retain their
offset until a named zone is selected. FAT has no zone or repeated-hour marker;
repeated local times choose the earlier UTC occurrence, and nonexistent local
times produce unknown metadata. See [timezone data](TIMEZONES.md).

The raw MCU RTC is treated as UTC and read once per second. **Server → Sync time**
can set it from a public time service; no additional INI setting is needed. Nintendo's
saved OS clock adjustment is neither read nor changed, and no second RTC
correction setting exists. Before synchronization, plausible RTC values may still be wrong.
Unknown/invalid dates are omitted from machine-readable facts rather than invented.
Older payloads reject this new key; remove it or restore the previous INI to roll back.

## Settings menu and brightness

The Settings tab previews brightness, the screen timeout and separate display/file log thresholds.
Use **Save settings** to keep changes across reboot. Levels use the existing
`error`, `warn`, `info`, `debug` order. Saving writes explicit
`log_display_level` and `log_file_level` overrides; `log_level` continues to act
as the fallback for either omitted override. Changing the file threshold does
not enable a disabled file log; use the File Log section to change `log_file`
and save to apply it.

**General → Screen off** cycles through the idle delays. Only local controls
reset the timer. In the last 15 seconds the screens use minimum brightness.
Closing the lid always turns both backlights off, including with **Never**
selected. Neither action suspends the console or interrupts file transfers.
See [display power and wake controls](INTERFACE.md#display-power).

`brightness` is a floating-point fraction, default **0.4**. Decimal syntax accepts
`0` or `1`, optionally followed by a decimal point and one to six digits; values
must be 0.0–1.0. Signs, exponents, NaN and infinity are rejected. The slider shows
percentage only. Zero means minimum luminance, not screen-off.

Luminance is rounded to the nearest integer using `min + brightness * (max-min)`.
Old 3DS/3DS XL/2DS bounds are 20–117 nits; New models use 16–142. Validated LCD
calibration may narrow these limits. Thus 0.0 and 1.0 always select the console's
usable minimum and maximum; 0.4 normally produces 59 nits on Old and 66 on New.
Values up to 64 nits remain recommended. Without calibration, the existing safe
fallback range is 20–64, and the fraction maps over that range.

Existing `backlight` integer values in nits still load, clamped to the model's
usable bounds and converted to a fraction. Explicit `brightness` takes precedence
regardless of order. Saving removes `backlight` and writes `brightness` with six
decimal places. The selected brightness previews immediately and persists only
on Save; the normalization does not alter stored LCD calibration.

At startup the private read-only NAND loader reads `ro/sys/HWCAL0.dat` and
`HWCAL1.dat`, using the configured AES key path just like other NAND reads.
The newest usable revision supplies the separate LCD polynomial coefficients.
Validation checks the record bounds, aging flag, CRC, finite coefficients and
safe PWM output across the selectable range. CRC is a corruption check, not
cryptographic authentication. Missing/invalid calibration leaves the donor
fallback in place, warns, and restricts nominal brightness to 20–64. No NAND
calibration or system settings are changed.

The FTP section also edits `mdns_hostname` and `port`. Enter a single name without
`.local`, or clear it to disable discovery. Port accepts 1–65535 and must stay
outside `passive_first`–`passive_last`. There is no privileged-port restriction
in the standalone runtime. Port 0 is rejected because it requests automatic
assignment. Existing INIs retain their configured port; the default of 21 applies
to fresh templates and startup without an INI. **Data ports** edits both endpoints.
Individual editors enforce 1–65535; drafts may temporarily conflict so either
endpoint can be changed first. Save validates the complete set: ordered range,
at most 256 ports, at least `max_sessions` ports, and no control-port overlap.
Invalid drafts stay editable, show an error, and never reach SD. ARM9 independently
repeats this validation before reading/writing the INI.
The Logs section groups the display threshold and screen history alongside
file logging controls. It edits `log_display_level`, `log_theme` and
`log_scrollback_bytes` (the last two under **Appearance**),
`log_file_level`, `log_file`, `log_file_max_bytes` (4096–16777216 bytes)
and `log_keep_files` (1–32 including the current file), plus the file threshold.
Numeric fields use a keypad and reject out-of-range values before Done.

File logging and rotation settings apply on Save. Enabling starts a fresh file.
Disabling lets queued output finish, sync and close. Changing the size or count
rotates the current file using the new policy. Reducing retention can remove
older recognized logs at that point. See [logging](LOGGING.md).

Saving writes these sixteen preferences plus any username/password explicitly
edited in the software keyboard. The legacy `allow_log_write` alias is replaced
with `log_file`, never emitted alongside it. Unedited credentials, Wi-Fi/IP settings and unrelated comments are preserved
byte-for-byte. Obsolete root and legacy write-gate entries are removed.
Username/password limits match INI parsing: nonempty printable ASCII, at most
32/64 characters; usernames cannot contain `:`. Spaces and punctuation are
literal, with no trimming or escaping. Done stages an edit; Save applies it.
After successful publication, new login attempts use the new credentials.
Existing authenticated sessions/transfers continue; a pending USER/PASS exchange
must restart with USER. Save failure does not change the runtime credentials;
the staged edit remains available to retry. Credentials are stored in plaintext
in the INI, just as when edited on a computer.
Credential saving works independently of FTP's local write unlock; only an explicit
change to protection off allows writes as part of Save.
Unsaved previews last until shutdown and survive network recovery. Save may
report busy during another storage operation or private NAND access; retry it.
A normal AP scan does not prevent saving.

For a first save, the writer creates missing `3ds` and `3ds/firmftp` directories,
rejects non-directory conflicts, and uses the same built-in default INI as
startup. Unedited defaults, including login, are preserved. It publishes the
new file with a non-replacing rename; an unexpected arrival is retained.
Existing INIs keep their unrelated settings and credentials.
The writer exclusively creates `3ds/firmftp/settings.tmp`, checks the full write,
synchronizes and closes it, then publishes through the existing replacement
transaction using `settings.bak`. File/ancestor locks apply. An unknown leftover
at either name is never overwritten. A failed save leaves the preview active and
reports an error; an ambiguous publication failure retains recovery files.
FAT replacement is not power-loss atomic: use safe shutdown, and retain a backup
of your INI. If recovery files remain, inspect/copy them before manually removing
only those files; restore the valid INI if its final name is missing. The total
INI limit remains 1536 bytes including comments; make room for new overrides if
saving a nearly full configuration fails. Do not edit the INI concurrently with
saving settings.

The Files section selects write protection and staged/direct uploads. FTP also
sets maximum sessions (1–32, bounded by the INI passive range). General selects the
IANA timezone; Logs sets screen history bytes (1650–8388608).
Protection and upload mode apply on successful Save without restarting. Each
accepted upload retains its starting mode, including resume, cancellation and
cleanup; later uploads use the saved mode, even on an existing connection.
Failed saves do not change either runtime policy. Port, passive range, session
limit and discovery-name changes restart only FTP after saving. While FTP is
running, Save asks for confirmation and warns that connected clients and active
transfers will be interrupted, including clients arriving during the save.
Cancel leaves the running service and draft settings intact. Accepted storage
operations drain before the shared configuration changes; Wi-Fi and the IP lease
remain active. If the new listener cannot open, the previous runtime endpoint is
restored when possible and Save remains available to retry; the INI retains the
new settings. Timezone and scrollback apply on Save without interrupting FTP.
The new display buffer retains as much recent visible history as fits.
Wi-Fi and IP settings remain NAND/INI-only.

Saving a named timezone writes its IANA identifier and removes
`timezone_offset_minutes`. Offset-only configurations retain their fixed offset
until a zone is selected; a region cannot be inferred from an offset alone.
