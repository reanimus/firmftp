# Connection dashboard

Both screens use LVGL with a light, rounded 3DS/Wii-inspired presentation.
The bottom screen presents connection details and controls; the top displays
chronological logs with filtering, ring scrollback and independent file logging. Network configuration is not edited in the UI: it continues to use
the INI override or saved system profiles.

Connect gives the IPv4 address visual priority, with port, discoverable hostname,
Wi-Fi network in a separate connection card. The username is not shown there.
Main navigation and Settings sections use LVGL tabviews with pill-shaped tab
bars. Only the selected page is populated; page controls are rebuilt when switching,
while staged settings and controller focus remain in application state. Input
callbacks defer page construction and deletion until LVGL dispatch has unwound,
keeping nested layout work off the input callback stack. The Settings tabview
is a screen-level sibling of the main tabview, with its controls directly in
the section page. This avoids four redundant container levels in LVGL's recursive
renderer; the host UI tests bound widget-tree depth across the exercised screens. Touch
swiping between tabs is disabled so drags belong to sliders and scrollable lists.
The bottom tab bar stays in one place: Connect, Transfers, Server and Settings. Long values are abbreviated
on the card. Login details, Server details, Software update and Sync time are
detail dialogs: labelled tiles on one fixed card that never scroll. A value steps
down through the font sizes until it fits its tile; only text too long for the
smallest size ends in an ellipsis.

Login details shows a Username tile, with the account's initial on a disc, and a
Password tile. Initially the password is a fixed eight-dot mask marked Hidden, so
only the FTP username is disclosed and the mask says nothing about its length.
Show password
reveals the password in the same tile, marked Visible, as large as fits: any
64-byte password wraps inside the tile. A bar and a seconds count show how long
it remains; the password
is erased on Close, B, tab changes, SELECT, shutdown, disconnection or after 30 seconds.
**QR code** encodes just the FTP URL with its IPv4 address and port.
Only after revealing the password can you choose **QR with login**. It encodes
the username and password with URI escaping and expires at the original
30-second deadline. Closing the lid, blanking the screens or changing the
endpoint dismisses the code. A scanner may retain the password in its history.
Wi-Fi credentials are never supplied to the UI. An empty SSID reads Not selected;
only the separate status line reports scanning. Login details explicitly says
Not configured when the username is empty. Server details identifies the shared SD root.

Server details has three pages, chosen from a switch bar at the bottom of the
dialog that mirrors the main tab bar. **Status** shows the state heading with its
guidance and an icon (ready, retrying or stopped), the shared folder, whether
file changes are allowed, open and busy connections against the session limit,
and free SD space. **Network** shows the Wi-Fi network, address, port, mDNS
hostname and measured signal, colored by the same thresholds as the header
bars. **About** shows the version, build identity, stage, numeric result, radio
state and last connection step. Each opening starts on Status.

When offline, Connect replaces the address/hostname with a short state heading
and two lines explaining the next step. It retains the selected network, hides
the unused port row, and keeps Login details accessible. Settings, SD,
export-folder, saved-network and firmware failures have distinct advice. Retry
states say that attempts continue automatically; authentication timeouts suggest
checking settings and signal without claiming that the password is wrong.
A malformed INI shows the physical line for a local syntax or value error,
or the relevant settings group for cross-field validation. Unrecognized zones
have separate guidance. Terminal failures never claim an automatic retry. Shutdown guidance asks the user
to leave the SD inserted while files close. Server details retains the build,
stage and numeric result alongside this guidance. These dashboard messages do
not add entries to the activity log or change retry/storage behavior.

Allow changes is directly accessible on Connect and shows Read only or Changes
allowed when appropriate. While the [low-battery lock](CONFIGURATION.md#battery-protection)
is in force the button reads **Charge to unlock** and is unavailable under
either protection setting, and Server shows **Battery low: files locked until
charging**. Transfers shows a summary of active transfers and connections above a scrollable
card list. Active cards come first, with the filename, direction, byte count,
client address and connection number. Listings, upload finalization and cleanup
have separate labels. Idle connections use compact Ready/Signing in rows.
Tap a card or use Up/Down and A to open **Disconnect client?**. Cancel is
selected first. Confirming interrupts just that connection, including its
active transfer. A client with multiple connections can continue using the
others or reconnect. The prompt closes if the selected session goes away.
Touch scrolling and held Up/Down work through all 32 supported connections.
Byte updates reuse widgets and preserve scroll position; the list clamps when
connections disappear.

Each transfer gets a new rate sample after at least one second. The rate uses
TCP-acknowledged download bytes or received upload bytes. A stalled interval
shows zero speed. Binary downloads with a nonzero known length also show a
progress bar, percentage and estimated time left at the latest nonzero speed.
A zero rate hides the estimate. For resumed downloads the total excludes the
skipped prefix. FTP uploads, text downloads and directory listings have no
reliable wire size. Receiving all the data is distinct from finishing the SD save.

**Recent files** keeps the last four file outcomes in memory for this launch,
newest first. It records successful uploads only after normal completion and
distinguishes cancellation from failure. It shows abbreviated filenames and
short explanations independently of log filters. Listings stay out of history.
The bounded FTP event queue also feeds logging, so an event dropped on overflow
can be absent from both. Full paths remain in configured logs.

Server contains state, permissions, a details dialog for root/build/technical
information, diagnostics, Sync time, Check for updates and safe power-off controls.
The running semantic version appears above the tab bar. The manual update dialog
shows the Installed and Latest versions side by side and a status panel whose
heading and icon follow the state: checking, update available, up to date,
downloading, installing, installed, failed or cancelled. The install path is not
listed, since it can be long; a missing launch file is still explained before
the fallback is offered. A newer stable version requires
pressing Install update. B/Close cancels network work, but an accepted SD install
finishes before shutdown. See [software updates](UPDATES.md).
The update
dialog spins while checking, downloading, waiting for storage or installing.
During download it also shows a bar, a percentage and the received and total
sizes, based on received body bytes versus the
verified manifest size. This bar does not represent SD write/sync completion;
installation retains its separate status. Failure, cancellation and completion
stop the busy indicator.

Sync time opens a chooser with one button per time service: Cloudflare
(`time.cloudflare.com`) and the NTP Pool (`firmftp.pool.ntp.org`, this project's
vendor zone). Choosing one starts
the request; the dialog stays open and reports that service's progress, with a
spinner only while resolving, waiting for a reply, or applying the clock. The
service that answered is marked, and the result also appears below the Server
buttons. A choice is
disabled offline, while a request is pending, for a minute after any request,
and for an hour after that service declines; the dialog says to wait when
neither can be used. It reopens on the service used last. The RTC is set
to UTC; the selected timezone still controls local display and file timestamps.
See [manual NTP](NETWORK.md#manual-ntp-clock-sync).

Settings has four sections selected by touch or D-pad/A: **General**, **FTP**,
**Files** and **Logs**. General previews brightness and selects an IANA timezone through an offline map/search picker with an All zones list.
The staged timezone name (or legacy fixed UTC offset) is visible below the
Timezone button without opening the picker.
**Performance boost (New models only)** appears on New 3DS, New 3DS XL and
New 2DS XL when L2 is available. Save switches both the CPU clock and L2
together. The preference has no effect on original hardware.

In the timezone picker, touch drags scroll; Up/Down follows entries beyond the screen edge automatically.
B returns to the parent region with the previous row focused.
Brightness uses a touch slider showing percentage. When focused, Left/Right
adjust by one percentage point (hold to repeat); Up/Down move to other controls.
There are no separate minus/plus buttons. 0% is the minimum
backlight, not screen-off. The calibrated model range bounds both LCDs. FTP edits username, password, discovery name and
listening port and maximum sessions. **Login** groups username/password edits,
showing only the username. **Data ports** contains only the passive endpoints.
B returns from either submenu to FTP settings. Files selects write protection and upload
mode; the whole SD is always shared. Below them, **Lock at 5%** and **Power off
at 0%** are switches for the two battery options, grouped under a caption that
says they apply on low battery when not charging. Both are staged like other
settings and take effect on Save. Logs groups the display threshold and
**Appearance** under **On screen**, followed by **On SD card** controls for
file logging on/off, threshold, size per file and retained file count. **File size** limits each SD log
file before rotation. **Appearance** opens a submenu, like the FTP ones, with
**Theme** and **Screen log**; B or the Logs section returns. Each press of
**Theme** selects the next log color theme and shows it on the top screen at
once. **Screen log** sets the in-memory scrollback capacity
and remains useful with file logging off. Both editors explain their destination. Save settings is available in every section and saves all staged
changes. Status distinguishes unsaved live previews (brightness, screen timeout, log thresholds and log theme),
changes applied on Save and endpoint edits that restart FTP. Controls are disabled during an accepted save. Only saving
an explicit change to protection off allows writes. See [configuration](CONFIGURATION.md#settings-menu-and-brightness).

Settings controls share left-aligned label/value text. A chevron opens an editor
or submenu; a circular arrow cycles upload mode. File logging and write protection
use LVGL switches with the entire row as the touch target. Log-level dropdowns
show Error, Warning, Info and Debug together. A opens the focused list, directions
select an option, A accepts, and B cancels. Touch selects an option directly.
Leaving the page or selecting another action dismisses an uncommitted choice.
Snapshots preserve the highlight while a dropdown is open. LVGL paints that
highlight across the list's full width after the list's own border, so the
list draws its border last and clips its corner strips to the rounded
outline: the highlighted option stays inside the border, including at the
first and last option. All settings controls,
including inline count buttons, are disabled during a save.
Actions such as **Save settings** remain ordinary buttons.

**Press and release POWER briefly** with the lid open. The MCU reports a
press after about 200 ms. This wakes the screens and opens a power-off
confirmation from any tab, even when idle. Release promptly, even if the
screen takes a moment to respond.
If transfers are active, the prompt warns that powering off will cancel them.
**Cancel** is selected by default. Press B to keep serving.

**Do not hold POWER for three seconds.** At that point the MCU can cut
power even after you release the button. Cancel cannot stop that countdown.
firmftp immediately starts [emergency cleanup](ARCHITECTURE.md#persistent-lifecycle)
without waiting for confirmation. Unsaved settings and incomplete transfers
may be lost.

If the SD card is removed, firmftp stops FTP and Wi-Fi and replaces any
open dialog with **SD card removed**. Tap **Power off** or press A.
Reinserting the card cannot resume service. Unsaved settings, buffered logs
and files being written may be lost.

Both the physical button and **Server → Power off** prompt when settings
are unsaved or a save is in flight.
**Save and power off** starts safe shutdown only after a successful save;
validation errors, busy storage and save failures keep the console running.
**Discard and power off** drops unsaved drafts and uses the usual safe drain.
It is disabled during an accepted save, which cannot be rolled back. **Cancel**
(or B) leaves the console running; it cancels only the requested poweroff, not
an accepted SD write. Cancel is selected initially. Immediately before shutdown, the server checks for active transfers, including
ones that began during a settings save. **Stop transfers and power off** confirms
interruption and starts the normal safe drain. **Cancel** or B keeps serving.
A completed settings save stays on SD. If applying a saved endpoint would
disconnect clients, Save again to apply it after cancelling shutdown. Idle
connections alone do not trigger a transfer warning. **Server → Power off**
is direct when there are no unsaved edits, pending saves or active transfers.

START has no action during normal operation. If either LVGL screen cannot
initialize, startup stops before mounting the SD or starting Wi-Fi. A minimal
text error screen shows the build ID and accepts a fresh START press to power
off; it does not provide a second service interface. Exception diagnostics
remain independent.

The name editor accepts one DNS label, without `.local`; clearing it disables
discovery. Numeric editors show a keypad and valid range. Save checks that the control port excludes the passive range, that the range
is ordered and contains 1–256 ports and enough ports for all sessions; size editors have Bytes/KiB/MiB selectors and a decimal numpad, with an exact byte
summary. Unit changes preserve the byte count; sub-byte fractions round down.
Session and retained-file counts use inline spinboxes (1–32); the retained
count includes the current log. Touch −/+ or focus the row and use Left/Right
(hold to repeat); Up/Down leaves the row. Edits are staged immediately and Save
persists them. Invalid individual values leave Done disabled. Conflicting port drafts may be
staged in any order, but Save refuses them with guidance.
Protection and upload mode apply on successful Save. Protection on locks new
writes; protection off allows them. Accepted uploads keep their starting mode.
Port, passive range, session limit and discovery-name changes require only an
FTP-service restart. Save asks for confirmation while serving, displays the client
count, and warns that connected clients and transfers will be interrupted.
Cancel keeps the draft and existing service. Saving failures leave clients alone;
successful saves drain storage before reopening FTP, without restarting Wi-Fi.
File logging, rotation, timezone and screen log size apply on Save. Changing sections or tabs preserves staged edits.

Username and Password open a full-screen LVGL keyboard: touch a key or navigate with
D-pad and press A. Letter keys use staggered QWERTY rows, with Shift on the
lower left, Backspace on the lower right, and a wider Space key below.
Shift changes case; Symbols exposes digits and punctuation; Space,
Back and Clear edit the text. Input is printable ASCII, up to 32 characters for
the username (no colon) and 64 for the password. Password entry always starts
blank and masked; it does not reveal the old password. Neither field may be
empty. The character count and trailing text remain visible for long entries.
The `lv_keyboard` widget handles key layout, hit testing and directional
navigation with custom text/numeric maps. The adapter keeps field limits,
validation and a bounded validation copy. An attached one-line `lv_textarea`
handles cursor positioning and horizontal scrolling. Tap the field to position
the cursor, or use the keyboard's left/right arrow keys; Back deletes before
that cursor. Password mode masks every character with no temporary reveal.
The current password draft and validation copy are erased on close. LVGL owns
its editing allocations; earlier reallocated storage is not guaranteed erased.
D-pad Left/Right follow LVGL's wrapping key order;
Up/Down move between rows. Size units are keyboard keys alongside the numpad.
Done or START stages the edit and returns to Settings; **Save settings** publishes it.
B backspaces at the cursor. Cancel or SELECT discards the current keyboard draft
without switching to log focus; switching tabs or powering off
also closes it. Unsaved staged edits are lost on shutdown. Successful saving
updates new logins immediately, leaves existing authenticated sessions/transfers
running and does not unlock FTP writes. See [save semantics](CONFIGURATION.md#settings-menu-and-brightness).

## Controls

Connect, Transfers, Server and Settings share a pill-shaped navigation track; a filled
segment marks the selected tab, separate from the raised action buttons.
Touch selects tabs and actions. L/R selects the previous/next tab immediately;
holding a shoulder does not repeat and pressing both together does nothing.
A tab change closes any dialog, erases a revealed password and returns D-pad
focus to the dashboard. Each tab remembers its action selection.

The D-pad moves focus spatially among enabled controls in all four directions,
preferring the same row/column; edges do not wrap. A activates the selected
control. On Transfers, Up/Down selects connections and scrolls through recent files. Dialogs do not scroll: the
D-pad moves among their buttons, which are stacked in Sync time. In Server
details Left/Right turns the page instead, without wrapping, and A activates
Close; B closes the dialog
except in keyboard editors, where it backspaces.
Holding a direction repeats. Scrolling stops at content boundaries, including
when all content fits or updates become shorter. Multiple simultaneous directions
cancel. Selected tabs use a filled blue background; action focus uses an outline.

Close is selected initially in dialogs, except Sync time, which starts on the
service used last. Tapping their body or outside does not
dismiss them or activate controls underneath. Snapshots update existing labels
without rebuilding the page or resetting focus.

Outside keyboard editors, SELECT switches D-pad focus between the dashboard and
top-screen log. A touch returns focus to the dashboard. Use Allow changes on the Connect tab to unlock
writes; X has no unlock action. START has no shutdown shortcut.
Diagnostics is a Server-tab action with a five-second cooldown; L+R no longer
triggers it. B never stops service, and there is no separate Stop server action.
Power off drains work, closes files and shuts down safely. Shutdown
suppresses unlock and diagnostic actions, including competing inputs in one poll.
The Connect action toggles between Allow changes and Protect files. Protect files
immediately blocks new mutations across all sessions; accepted uploads and
metadata operations finish or clean up normally. It does not abort transfers.
Recovery relocks writes when protection is on. Saved policy changes apply immediately; unsaved drafts do not alter service.

## Screenshots

Press **HOME** once to save both screens as a 400 × 480 PNG in
`sd:/3ds/firmftp/screenshots/`. The bottom screen is centered below the top
screen with black margins. A brief notice reports success or failure.
Filenames use local FAT time and a sequence number, such as
`20261213-092436-002.png`, or `screenshot-002.png` without a valid clock.
Existing files are preserved. Wait for the notice before taking another shot.
If the screens are dim or off, the first press only wakes them.

A revealed password, login QR code or password editor requires confirmation
for each capture. Choose **Save** to capture the original view, or **Cancel**
(default) or B to return. The 30-second reveal deadline continues to run.
The public address QR needs no confirmation. Review both screens before
sharing images, including any filenames or network details in the log.
Authenticated FTP clients can read screenshots even while writes are locked.

ARM11 handles MCU HOME events separately from POWER, lid and charger events.
After LVGL dispatch, it repaints
both screens and converts the native framebuffers to RGB. The bundled
LodePNG encoder uses stored DEFLATE blocks for predictable work (about
563 KiB per capture). ARM9 serializes the save with other SD operations,
syncs and closes an exclusively created temporary file, then renames it.
A failed close or uncertain rename can leave a private image in a `.tmp`
file in the same directory. Shutdown drains accepted writes.

## Display power

**Settings → General → Screen off** cycles through 30 seconds, 1, 2, 5 or 10
minutes and Never. The default is 5 minutes. The change applies immediately.
Use Save settings to keep it across launches. The final 15 seconds use the
calibrated minimum brightness. At minimum brightness this step has no visible
effect. Both backlights then switch off. Closing the lid turns them off
immediately even when the idle timer is disabled.

Open the lid to restore the selected brightness. With the lid open, a button
or touch wakes a dim or dark screen. Release all controls before the next
action. Closing the lid during a press cancels the gesture, and blanking
conceals a revealed FTP password. Transfers, Wi-Fi recovery, logging and
settings saves continue. Network activity never resets the idle timer.

At 10% battery or below while not charging, the dashboard shows **Low battery**.
An active transfer also produces a single warning subject to log filtering.
Charging or a reading above 12% rearms the warning. It does not interrupt
transfers or wake the screens. The 5% and 0% alarms can do more: see
[battery protection](CONFIGURATION.md#battery-protection). Neither shows a
dialog; the write lock is visible on Connect and Server, and the critical
shutdown starts at once like a held POWER button.

ARM11 checks the MCU shell events in application context, separately from
charging and LCD events. A status read at startup and on transitions resolves
coalesced events. While closed, a once-per-second check recovers a missed
open event. Only the backlights change power state. The main loop, LCD
framebuffers and monotonic clocks remain active.

## Ownership and port

The application supplies bounded, non-secret snapshots; LVGL callbacks return
requested actions rather than executing storage/network work. The FTP snapshot
accessor copies public metadata without advancing clients or retaining pointers.
UI polling occurs in ARM11 application context at most every 33 milliseconds;
ordinary status is sampled every 250 milliseconds. No UI work runs in IRQ context.

Each display uses its own RGB565 partial draw buffer (24 rows) and a synchronous
CPU copy into its libn3ds column-oriented framebuffer, followed by explicit cache
flushing. Touch stays bound to the bottom display. Release samples retain the last valid
contact position because the native adapter has no coordinates after lift-off. No GPU or graphics DMA is
introduced. Software rendering enables RGB565, ARGB8888, premultiplied ARGB8888
and A8 only. Alpha formats remain available for glyph masks and intermediate
layers, including rounded child clipping; swapped RGB565, RGB565A8, RGB888,
XRGB8888 and grayscale/indexed destinations are disabled. New image assets or
rendering features must be checked against this format selection. Both screens are required for startup; exception output continues
to use the donor console.

The top viewer names the display threshold in its header, for example
`Activity Log (Info)`. A separate line shows `Log File Enabled (Debug)`,
`Log File Disabled`, `Log File Closed` or `Log File Error`; errors take precedence
over closed status. The header uses Montserrat 16; status and controls use
Montserrat 10. Live/History is right-aligned in the footer, opposite the legend:
`L/R: Tabs / D-pad + A: Navigate / SELECT: Logs`, or with log focus,
`Up/Down: Scroll / Left: Page Up / Right: Follow Live`. Only activity entries
use monospace text. The viewer borrows the existing 6x10 donor bitmap through
an LVGL font adapter, retaining exact 66-column ASCII wrapping. Nineteen rows fit
below the header. The byte ring and row-scroll offset remain in the native logger;
LVGL copies only the visible page. File-only events do not invalidate that page,
and disabled file output does not disable display updates. Status-only changes
(such as file closing) also refresh the header without requiring another event.
The existing 1,650-byte minimum scrollback remains conservative for this viewport.

Each row takes the color of its entry's level: errors, warnings, ordinary
activity and debug detail each have their own, and every row of a wrapped
entry shares it. The `[I]`-style level letter is therefore left out on screen,
which gives each entry three more columns; log files keep it and are never
colored. A log theme supplies those four colors together with the colors of
the whole top screen: the page, the log card, header text, hints, the title
and signal bars, the alert color for a low battery or a failed log file, and
the charging color. **System**, the default, is the original look and matches
the bottom screen, with amber warnings, bright red errors and magenta debug
lines, chosen so that errors and debug detail stand out from ordinary
activity. Its header alerts use the same bright red, which is deliberately
brighter than the red on the bottom screen. **Solarized Light**, **Solarized
Dark**, **Gruvbox Dark**, **Dracula**, **Nord**, **Catppuccin Mocha**, **Tokyo
Night**, **Atom One Dark** and **Rose Pine** use the palettes of those
projects; see [references](REFERENCES.md). Rosé Pine is shown without its
accent because the interface fonts hold ASCII and symbols only; the host test
checks that every theme name can be drawn. The **Theme** button steps through
all ten in that order and wraps around. A theme changes
colors only: layout, wrapping and scrolling are the same in all of them, and
the bottom screen is not themed. The host test checks that every theme's four
level colors differ and keep at least a 3:1 contrast with its log card.

The header groups SD used/total capacity (decimal MB/GB/TB), Wi-Fi bars, battery icon
and percentage, and local 24-hour time on one line at the top right, beside the
log title. Clock and battery have fixed-width, centered slots (30 and 42
pixels). Slot boundaries have six-pixel gaps; changing digits, unavailable
readings or the charging icon cannot move Wi-Fi or storage. Storage stays
right-anchored beside Wi-Fi. Both capacity values retain one decimal place,
truncated to avoid overstating space; decimal units keep large cards compact.
The log title, file status and viewport retain their positions. Wi-Fi has no text
label: a red X overlays the bars until connected. The RTC is treated as UTC;
the selected IANA timezone supplies local time with automatic DST. Without one,
`timezone_offset_minutes` remains the fixed-offset fallback.
Battery uses the MCU's checked percentage read every five seconds; a failed or
invalid read shows `--%`, distinct from 0%. While actively charging, the battery-level icon turns green; its shape still
shows the current level and the percentage keeps its normal color. The checked read of
MCU register 0x0f bit 4 distinguishes charging from simply attaching a charger
(bit 3); a failed status read clears the charging indication.
Charging status is read once initially. Charging-start/stop interrupts then
trigger a checked status read on the next UI update (normally within 250 ms).
Only battery percentage is polled every five seconds; that timer does not read
charging status. A failed status read clears the indication until another event
or a new boot provides a successful read.
The donor ISR only marks work pending; the shared MCU dispatcher performs the
read in application context and preserves other event bits. firmftp reads pad
and touch directly rather than calling `hidScanInput()`, so telemetry owns the
two charging bits that the unused donor HID scanner would otherwise consume.
Coalesced transitions are resolved by reading current status. No handler
changes are needed. The same sampler also takes the low-battery interrupt,
which the donor leaves masked: startup clears only that bit of the donor's
default mask, and each alarm forces an immediate checked read of the level
and charging state before the battery policy sees it. Register provenance: [GBATEK MCU Power Status Flags](https://problemkaputt.de/gbatek.htm#3dsi2cmcu02h08h0fh27h58h59hstatus).
An unavailable clock shows `--:--`.
Wi-Fi bars use validated average beacon RSSI from the existing bounded five-second
NWM statistics request, with valid receive-packet RSSI also accepted. This works
without FTP traffic; it does not initiate scans. Four/three/two/one bars mean at
least -55/-67/-75 dBm/below -75 dBm respectively; these are display thresholds,
not connection policy. After 15 seconds without a valid sample, connected Wi-Fi
shows gray bars without an X. Searching, connecting and offline states show gray
bars with a red X and do not retain old signal strength. A missing statistics
reply is retried after a pause that grows to at most five minutes, and the bars
return with the next valid sample. A rejected request or an unsupported report
disables that optional sampler for the attempt. Neither affects the connection.
See [target statistics](WEP-NATIVE-ORDER.md#optional-target-statistics) for the
validated layout and DEBUG snapshot fields used to diagnose unavailable samples.

SD capacity is the mounted filesystem's usable cluster capacity, excluding its
reserved metadata area. Startup uses cached geometry and any trusted FSInfo
count. If the volume boot sector or any FAT copy indicates a dirty mount,
firmftp warns the user and ignores the saved count. It preserves the dirty
marker for a filesystem checker. When usage is unknown, ARM9 counts one FAT
sector between filesystem requests. Startup and network service can proceed
while used space shows `--`. The FAT16/32 scan adjusts its counted prefix
when normal file operations allocate or free clusters; remount resets progress.
A scan I/O error disables optional counting until remount, leaving usage unknown.
Each step can read one sector and flush the existing dirty FAT window; native
per-operation disk deadlines still apply. FAT12/exFAT background counting is not
implemented (the supported SD layout is FAT32).

A DEBUG startup summary separates display/IPC setup, mounting, cached capacity
lookup, configuration, export-root validation and logging setup. During service,
at most once every five seconds and only with both storage owners idle, a
read-only IPC copies cached counts without scanning or disk I/O. FatFs maintains
the completed count as files/directories allocate and release clusters. No NAND
capacity or private-volume data is returned.

LVGL/ThorVG and project UI code live in a page-protected executable FCRAM
section. Immutable assets follow on a page boundary and remain non-executable.
The DSP guard page is preserved; TLS/selected crypto code still uses DSP.
ARM11 startup and network code remain in AXI. Core 0 switches from its AXI
bootstrap stack to a guarded 64 KiB FCRAM stack after MMU setup; other-core stacks
remain in AXI. Newlib/FCRAM supplies image buffers and other allocations; bounded
UI snapshots use the existing FCRAM workspace. Mutable font caches stay in AXI.
ELF/FIRM checks account for executable/constant boundaries and older rollback
images. See [memory ownership](ARCHITECTURE.md#memory-and-platform-ownership).

`app_ui.c` owns the single private context, screen/dialog lifetime, action routing
and application-facing API. `app_ui_settings.c` builds and refreshes settings;
`app_ui_settings_controls.c` owns dropdowns and inline count adapters;
`app_ui_keyboard.c` owns text/numeric/size editor presentation;
`app_ui_timezone.c` owns the scrollable zone list and `app_ui_zone_map.c` owns map/search;
`app_ui_details.c` owns the tile-based login, server, update and time dialogs; `app_ui_widgets.c` provides
shared styles. Their private declarations are in `app_ui_internal.h`.
`app_ui_log.c` remains the independent top-screen viewer. These modules borrow
the same application-context state; none performs storage or network work.
Closing a dialog centrally deletes its widget tree and erases editor secrets.

Touch uses the donor codec ADC and a bounded SPI path. Calibration comes from the
16-byte system configuration block 0x00040000 using the existing validated,
read-only save extractor. A saved-network extraction also supplies calibration;
with explicit Wi-Fi configuration, a calibration-only read does not parse network
profiles. Temporary save buffers are erased. Invalid/missing calibration or SPI
failure disables touch and leaves button operation available. No calibration is
written to NAND or SD. These newly exercised hardware paths require hardware
validation; host calibration arithmetic is not evidence of physical accuracy.

## Dependency and validation

LVGL 9.6.0 is pinned under upstream/lvgl. Selected sources and notices are
reconstructed through the dependency recipes; normal builds remain offline.
The minimal software renderer excludes OS/GPU backends, demos and image decoders.
The native archive uses path-preserving objects to avoid source basename collisions.
LVGL/UI objects disable LTO in both variants so the linker can reliably assign
them to DSP; the remaining release application retains LTO.

The host suite renders both real displays in memory, checks control routing and
compares a full-width log row pixel-for-pixel with the donor bitmap. Native logger
tests cover adjacent wrapped rows, paging, history anchoring, status-only changes
and disabled file output through the graphical hook. Optional
PPM output uses synthetic connection values. Touch mapping tests cover bounds,
malformed calibration and clamping. Build/layout and hardware validation status
belongs in the active test request; this guide makes no hardware-pass claim.

With write protection off, Connect shows a disabled **Writes allowed** button;
new authenticated sessions can mutate files without a local unlock. With it on,
**Allow changes** and **Protect files** retain their existing per-boot behavior.
The timezone prototype combines an SVG world map, representative IANA locations,
word search and explicit confirmation. All zones retains the continuous
region/subregion list. See [timezone picker controls and limits](TIMEZONES.md).
Network profiles and IP configuration have no GUI overrides.
