# Maintenance opportunities

The current LAN file-management feature set is implemented. This page lists
potential improvements, not release blockers or authorization to begin unrelated
work. See [support and limits](RELEASE.md) for scoped hardware coverage and
[architecture](ARCHITECTURE.md) for ownership boundaries.

## Performance and responsiveness

- Use [debug diagnostic snapshots](LOGGING.md#runtime-measurements) to compare stack usage, heap fragmentation indicators and UI latency during concurrent
  transfers, map zooming and HTTPS work. Static memory budgets do not establish
  runtime headroom; optimize demonstrated bottlenecks rather than moving code
  or expanding buffers speculatively.
- [`tools/throughput_client.py`](TESTING.md#throughput-baseline) measures
  upload, server-hash and download rates with integrity checks. The first
  hardware baseline (2026-12-23, debug `1ea34910ff5f`, 2 MiB x 3, Original
  3DS XL, staged uploads) gave medians of 172, 321 and 287 KiB/s.
  One read-only pass over the 1.9 MiB payload on the v1.5.0 release candidate
  gave 341 KiB/s for the server hash and 343 KiB/s for the download.
  A profile minutes earlier on the same console gave 34, 76 and 41 KiB/s, and
  the server hash moves no file data over the network. That session's
  **Server → Diagnostics** snapshot averaged 3.5 ms per SD read and 4.9 ms per
  write, which is what the fast rates amount to per KiB; the slow state adds
  10 to 25 ms between storage requests instead. The console was moved between
  the two runs. It stayed associated with one access point throughout, the
  strongest seen at connect (-37 dBm), and the signal sampler had stopped
  after 15 seconds, so the link quality during either run is unknown; lit
  screens were ruled out by a fast read-only run. A weak link explains
  slow transfers but not a slow hash, so repeat a read-only run at the far
  position before tuning anything below. A later session saw two statistics
  replies arrive more than a second late in fifteen minutes, which points at
  pauses in the application loop; `late_reports` in the diagnostics counts
  them. Candidates to measure
  one at a time, each a hypothesis until then: the 1 KiB storage request
  (`FTP_CHUNK`, one ARM9 round trip per KiB), the 4 KiB TCP receive window and
  1024-byte MSS in `include/lwipopts.h`, `TCP_QUEUE_OOSEQ 0` (a lost frame
  discards everything behind it), and the polled 16-bit SDIO path. The hash
  rate separates storage from network cost.
- ARM11 AXI has about 12 KiB free in the debug variant and 20 KiB in release,
  after the updater's own ciphers and hashes moved to DSP. New code that only
  runs after MMU and heap setup can be placed by object name in the FCRAM text
  section or, for updater code, in DSP (`arm11/arm11.ld`, with `-fno-lto` in
  `arm11/lvgl.mk` or `arm11/Makefile`), as the UI, battery policy and manual
  time sync are.
  Startup-only parsers such as `firmftp_config.o` and `system_save.o` are
  candidates if more headroom is needed.
- SD free-space scans are incremental, but other FatFs operations remain
  synchronous. Unusual allocation/directory scans and NAND OPEN latency are
  not fully characterized. The [storage budgets](STORAGE-TIMEOUTS.md) cover
  practical use, not arbitrary failing media. A broad FatFs rewrite is not planned.
- A failed SD command surfaces only as its FatFs result, for example
  `result 8`. The controller status bits, the card status and the sector are
  not kept, so a contact fault, a timeout and a card-reported error look
  alike, and **Server → Diagnostics** shows nothing about it. The driver does
  not retry, and file logging stays off until the next launch. Recording the
  last failure would have explained the two refused downloads that followed
  the knocked-card failure noted under [reliability](RELEASE.md).

## CI and toolchain upkeep

Validation builds both variants once and retains an exact-commit release candidate.
Tag publication reuses it, waits for an active build, or dispatches a build when
none is reusable. Formatting and the entire build workflow must succeed first;
PR artifacts are ineligible. See [release automation](RELEASE.md#tagged-github-releases).
The cross-workflow integration still needs its first live branch/tag run after
these workflow changes; local tests cover selection and asset validation.

Maintain pinned dependency/tool identities and the Python 3.9 floor. The
[dependency assessment](DEPENDENCY-ASSESSMENT.md) records reviewed snapshots;
it is not a continuously current advisory feed. Revisit it when updating enabled
code or responding to a concrete advisory. Avoid refreshing pins solely because
an unrelated upstream commit exists.

## Regression coverage worth preserving

The owner/module extraction, wpa_supplicant and lwIP upgrades, TF-PSA-Crypto
migration, FatFs fixes, FCRAM layout, LVGL map/keyboard and updater are completed
work. The operator has verified upgrades; do not schedule another generic
upgrade acceptance test merely because an older document called it pending.
Specific failure paths or new changes can still justify focused tests.

Retain actual-production-code tests for socket/storage lifetimes, interrupted
uploads, short I/O/sync/publication failures, FatFs alias/ancestor locks, IPC cache
ownership, supplicant replay/key lifetime, settings serialization and updater
validation. Inject storage failures on host fakes before hardware. Add regression
coverage for reproduced defects; further module splitting needs a concrete benefit.

## Optional compatibility and feature work

The [support matrix](RELEASE.md#supported-configurations) and
[saved-network guide](SYSTEM-NETWORKS.md#hardware-coverage) identify combinations
without dedicated hardware coverage. Those gaps do not require repeating every
legacy radio/client test. Multiple explicit INI networks, IPv6, active FTP,
FTPS/SFTP, enterprise Wi-Fi and WPA3/PMF are optional extensions, not unfinished
promises. Hardware/radio constraints need investigation before committing to them.

The stream-lifetime recovery investigation is closed for the tested scenario;
reopen it only if a failure recurs. Do not restore the withdrawn radio keepalive
command without evidence. Keep USB monitor captures for focused debugging because
long recordings have reception gaps. Pi power readback is not evidence of useful
RF attenuation; signal ranking was tested using physical placement and measured RSSI.

## Documentation policy

The README gallery holds console captures taken before v1.5.1: every top screen
still shows the level letter, and `log-settings.png` shows the Screen log
button that moved to **Logs → Appearance**. Replace them from HOME captures on
a console when convenient; a host render is not a console capture.

Keep current behavior in subsystem guides, evidence in RELEASE, and only open
opportunities here. STATUS is a short navigation page. Local deployment scripts
remain operator tooling unless a broader workflow is requested. Historical
milestone filenames in cleanup fixtures/history do not mean old payload binaries
are being published.
