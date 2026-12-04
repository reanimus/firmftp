# Configuration

The runtime INI is `sd:/3ds/firmftp/firmftp.ini`. Start from the public
[template](../config/firmftp.ini), filling private values locally. It deliberately
has no usable credentials. The complete commented
[firmftp.ini.defaults reference](../config/firmftp.ini.defaults) lists every
setting, accepted values, omission defaults and required/template values. It is
reference-only, not a loadable configuration. Firmware remains a separate runtime input.

INI syntax is `key=value`, without sections, quoting, escapes or inline comments.
Blank lines and lines beginning `#` are ignored. Spaces in values are literal.
LF and CRLF are accepted. Maximum file size is 1536 bytes; each line is at most
127 bytes. Unknown/duplicate keys, missing required values and invalid bounds
fail visibly before serving. Credentials are never printed in parse errors.
Host/native parity tests combine maximum-length fields, both SSID encodings,
saved-network fallback, reordered settings and the exact file-size limit. These
valid combinations fit the existing bounded Wi-Fi/FTP text adapters; those
adapters are not used when decoding the saved NAND profiles.

| Setting | Default / requirement |
| --- | --- |
| `schema` | Required: `firmftp-v1` |
| `export_root` | `sd:/` (whole SD) when omitted; explicit values must name an existing directory |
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
| `port` | Template 2121; 1024–65535 |
| `passive_first` / `passive_last` | Template 50010 / 50073; 1024–65535, ordered, at most 256 ports and enough for max_sessions |
| `max_sessions` | Template 4; 1–32 |
| `upload_mode` | `staged` when omitted; `direct` retains partial files for resume but overwrites in place; see [FTP](FTP.md) |
| `allow_writes` | 0 when omitted; 1 permits local UI unlock, not automatic writes |
| `timezone_offset_minutes` | 0; fixed minutes east of UTC, -840 through 840; see clock behavior below |
| `log_level` | `info`; shared fallback for both outputs: `error`, `warn`, `info`, `debug` |
| `log_display_level` | Inherits `log_level`; overrides the screen threshold independently of INI order |
| `log_file_level` | Inherits `log_level`; overrides the file threshold independently of INI order; does not enable file logging |
| `log_file` | 0; set 1 for SD logging, independent of FTP write unlock |
| `log_scrollback_bytes` | 196608; 1650–8388608 bytes |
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
saved profile. Saved DNS/proxy/MTU settings are not applied: the FTP server needs
no DNS/proxy client and retains its normal interface MTU.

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

## SD export root

Omitting `export_root` selects `sd:/`, exposing the entire SD. An explicitly
configured root is preserved; empty values are invalid. Any existing SD directory is allowed, including
configuration, firmware, log and payload locations. These known sensitive roots
and ancestors warn at startup: `sd:/`, `sd:/3ds/`, `sd:/luma/`, and directories
inside `sd:/3ds/firmftp/` or `sd:/luma/payloads/` (case insensitive).

Use a canonical ASCII path ending in `/`, at most 111 characters. Dot components,
repeated separators, drive/device syntax, backslashes, trailing dots/spaces and
wildcards are invalid. Use actual directory names, not generated FAT short aliases;
the payload checks every component's directory entry. Missing/non-directory roots
fail closed with no fallback. FTP `/` maps to precisely this selected root.

Both the deployment helper and running payload reject missing configured
directories; create a desired subdirectory before selecting it. An explicit
invalid, missing or ambiguous directory never falls back to `sd:/`. Write opt-in and local unlock apply
also when exporting the entire SD. No other volume or virtual filesystem is exposed to FTP.

## Reload and compatibility

Network recovery reloads INI Wi-Fi/FTP settings and relocks writes. Saved profiles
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

`timezone_offset_minutes=0` is optional and defaults to UTC. Set minutes east of
UTC: `120` for UTC+2 or `-420` for UTC−7; accepted range is -840 through 840.
This single offset converts UTC RTC time to local FAT time for writes, and local
FAT time to UTC for FTP MDTM/MLST/MLSD. It is fixed: update it manually for DST.
Older timestamps lack timezone/DST history and may be ambiguous.

The raw MCU RTC is assumed to contain UTC, as intended for the operator's future
NTP synchronization. The FIRM only reads it, once per second. Nintendo's saved
OS clock adjustment is not read, and no second RTC correction setting exists.
Before that independent synchronization, plausible RTC values may still be wrong.
Unknown/invalid dates are omitted from machine-readable facts rather than invented.
Older payloads reject this new key; remove it or restore the previous INI to roll back.
