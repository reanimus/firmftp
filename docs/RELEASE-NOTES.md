# firmftp v1.5.1

## What's new

- **Color-coded log.** Each line of the top-screen log is colored by its
  level: errors, warnings, ordinary messages and debug detail each have their
  own color. The `[I]`-style letter after the time is no longer shown on
  screen, which leaves three more characters for each message. Log files on
  the SD card are unchanged and keep the letter.
- **Log themes.** **Settings → Logs → Appearance → Theme** recolors the whole
  top screen. Choose System (the default), Solarized Light, Solarized Dark,
  Gruvbox Dark, Dracula, Nord, Catppuccin Mocha, Tokyo Night, Atom One Dark or
  Rose Pine. Each press shows the next theme right away; **Save settings**
  keeps it. The INI setting is `log_theme`.
- **Screen log size** moved from the Logs page to **Logs → Appearance**.
- **Fixed: dropdown highlight.** The highlighted option in the log level
  lists no longer draws over the list's border and rounded corners.

The palettes of the themes other than System come from the Solarized,
Gruvbox, Dracula, Nord, Catppuccin, Tokyo Night, One Dark and Rosé Pine
projects, all MIT-licensed. Their notices are in `licenses/log-themes.txt` in
the bundles.

## Installation and rollback

On v1.3.0 or later, use **Server → Check for updates**. On v1.2.0 or earlier,
copy `firmftp-v1.5.1.firm` to `sd:/luma/payloads/` via FTP or SD, power off
safely, then select it in Luma. Those older updaters cannot load the memory
layout introduced in v1.3.0.

Existing settings work without migration. Keep your previous payload and INI
for rollback. After saving settings in v1.5.1, restore the previous INI or
remove `log_theme` before launching v1.5.0, which refuses to start with a
setting it does not know. Builds older than v1.5.0 also need `new3ds_boost`,
`low_battery_lock` and `critical_battery_drain` removed.
