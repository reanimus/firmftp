# firmftp v1.5.0

## What's new

- **Battery protection.** At the console's 5% battery alarm firmftp refuses
  new file changes until you start charging; operations already accepted may
  finish. At the 0% alarm it closes files and powers off. Both are on by
  default: see **Settings → Files → Lock at 5%** and **Power off at 0%**.
- **POWER button.** Pressing and releasing POWER asks before powering off.
  Holding it starts a forced shutdown that tries to close files first.
- **SD card safety.** Removing the card stops FTP and Wi-Fi and only offers
  **Power off**. A card that was not shut down cleanly is reported at startup
  so you can check it on a computer.
- **Screenshots.** HOME saves both screens to one PNG in
  `sd:/3ds/firmftp/screenshots/`. It asks first while a password is showing.
- **New 3DS performance boost.** On New 3DS, New 3DS XL and New 2DS XL,
  **Settings → General → Performance boost** runs at 804 MHz with the L2
  cache. It is on by default.
- **Clearer details.** Login details, Server details, Software update and
  Sync time are laid out as labelled tiles and no longer scroll. Server
  details has Status, Network and About pages: press Left or Right, or tap
  the switches at the bottom.
- **Sync time** now lets you choose Cloudflare or the NTP Pool instead of
  using NIST.
- **Wi-Fi bars** keep updating for the whole session. Previously one missed
  reading could leave them empty until the next connection.
- **FTP** adds append (`APPE`) and server-side SHA-256 (`HASH`, `XSHA256`) to
  verify a file without downloading it.
- **Fixed: `425 No passive port available`.** Many transfers in quick
  succession could use up the passive port range while earlier connections
  were still closing. Ports now rotate through the range, and when every port
  is in use a new transfer can reuse one whose earlier connection has already
  closed.
- **Fixed: false Wi-Fi radio timeouts during slow work.** The radio's command
  deadline no longer counts time the application spends elsewhere, such as a
  step of the update check's secure connection or a screen refresh.
- **Software updates** use TLS 1.3 when available and fall back to TLS 1.2.
  A check is refused while the console clock is earlier than this release:
  use **Server → Sync time** first.

## Installation and rollback

On v1.3.0 or later, use **Server → Check for updates**. On v1.2.0 or earlier,
copy `firmftp-v1.5.0.firm` to `sd:/luma/payloads/` via FTP or SD, power off
safely, then select it in Luma. Those older updaters cannot load the memory
layout introduced in v1.3.0.

Existing settings work without migration. Keep your previous payload and INI
for rollback. After saving settings in v1.5.0, restore the previous INI or
remove `new3ds_boost`, `low_battery_lock` and `critical_battery_drain` before
launching an older build.
