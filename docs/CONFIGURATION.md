# Configuration

Current payloads read only `sd:/3ds/firmftp/firmftp.ini`. Start from the public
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

| Setting | Default / requirement |
| --- | --- |
| `schema` | Required: `firmftp-v1` |
| `export_root` | Required; template `sd:/ftp/` |
| `firmware_profile` | Required: `ar6014-nwm-11264` |
| `nand_keys_path` | `sd:/gm9/out/aeskeydb.bin`; optional SD AES key database for NAND loading; see [firmware](FIRMWARE.md) |
| `ssid` | Required network name, 1–32 UTF-8 bytes |
| `wifi_passphrase` | 8–63 printable ASCII characters; derived on console |
| `wifi_pmk` | Alternative to passphrase: exactly 64 hex digits |
| `ip_mode` | `dhcp`; `static` uses the manual IPv4 fields below |
| `ip_address` / `ip_netmask` | Required with `ip_mode=static`; dotted-decimal IPv4 address and contiguous netmask |
| `ip_gateway` | Static mode only; optional, defaults to `0.0.0.0` (local subnet only) |
| `mode` | Required; `ftp` for normal use, `memory` for the finite diagnostic |
| `username` / `password` | Required nonempty FTP credentials, up to 32 / 64 characters |
| `port` | Template 2121; 1024–65535 |
| `passive_first` / `passive_last` | Template 50010 / 50073; 1024–65535, ordered, at most 256 ports and enough for max_sessions |
| `max_sessions` | Template 4; 1–32 |
| `upload_mode` | `staged` when omitted; `direct` retains partial files for resume but overwrites in place; see [FTP](FTP.md) |
| `allow_writes` | 0 when omitted; 1 permits local X unlock, not automatic writes |
| `log_level` | `info`; shared fallback for both outputs: `error`, `warn`, `info`, `debug` |
| `log_display_level` | Inherits `log_level`; overrides the screen threshold independently of INI order |
| `log_file_level` | Inherits `log_level`; overrides the file threshold independently of INI order; does not enable file logging |
| `log_file` | 0; set 1 for SD logging, independent of FTP write unlock |
| `log_scrollback_bytes` | 196608; 1650–8388608 bytes |
| `log_file_max_bytes` | 1048576; 4096–16777216 bytes per rotating file, including header |
| `log_keep_files` | 8; 1–32 files total, including the active file |

Specify exactly one Wi-Fi credential form. `scan_ssid_hex` remains an alternative
to `ssid` for arbitrary SSID bytes; never specify both. `allow_log_write` remains
an alias for `log_file`; specifying both is invalid. File log size/count settings
are optional, so existing unified INIs receive the new rotation defaults.

## Manual IPv4

DHCP remains the default when `ip_mode` is omitted. To use a fixed address:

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

`sd:/` exposes the entire SD. Any existing SD directory is allowed, including
configuration, firmware, log and payload locations. These known sensitive roots
and ancestors warn at startup: `sd:/`, `sd:/3ds/`, `sd:/luma/`, and directories
inside `sd:/3ds/firmftp/` or `sd:/luma/payloads/` (case insensitive).

Use a canonical ASCII path ending in `/`, at most 111 characters. Dot components,
repeated separators, drive/device syntax, backslashes, trailing dots/spaces and
wildcards are invalid. Use actual directory names, not generated FAT short aliases;
the payload checks every component's directory entry. Missing/non-directory roots
fail closed with no fallback. FTP `/` maps to precisely this selected root.

The deployment helper explicitly provisions a missing configured directory;
the running payload does not. Write opt-in and local unlock apply
also when exporting the entire SD. No other volume or virtual filesystem is exposed to FTP.

## Reload and compatibility

Network recovery reloads Wi-Fi/FTP settings and relocks writes. Logging allocation,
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
