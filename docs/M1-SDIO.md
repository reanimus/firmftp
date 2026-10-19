# M1: isolated radio identification

Detailed source-review and experiment record. Milestone-specific pending/failure
labels below apply to those artifacts; use [status](STATUS.md), [architecture](ARCHITECTURE.md)
and [testing](TESTING.md) for current behavior and acceptance limits.

M1-SOURCE-001 / SOURCE_REVIEWED. M1-HOST-001 / HOST_TESTED.
M1-001 / HARDWARE_FAIL stopped at CIS_FORMAT on its first attempt. The parser
follow-up M1-002 / HARDWARE_PASS completed one confirmed cold launch. Five confirmed
M2-001 cold launches subsequently covered the identification repetition target
with the same probe, so M1-003 was superseded. M2-005/006 now complete M2 with five
successful reported cold scans. M0 `m0-debug-c15953d30020` remains the accepted
base on the operator's 3DS XL / Luma3DS 13.4; all issued bundles are preserved.

## Pins and implementation evidence

- [libn3ds TMIO map and register layout](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/include/drivers/tmio.h),
  [ownership](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/include/drivers/tmio_config.h),
  [GPIO aliases](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/include/arm11/drivers/gpio.h),
  [native radio scaffold](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/source/arm11/drivers/wifi/wifi.c)
  establish the ARM11 radio block at 0x10122000, GPIO interface-select and active-low
  reset. The donor's Wi-Fi driver is unfinished and is not linked. Its ignored
  errors, fixed 5 ms function-ready sleep and 25 MHz change are not used.
- [Calico SDIO](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/sdio.c)
  and [wire definitions](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/include/calico/dev/sdio.h)
  provide CMD0/5/3/7 enumeration, CMD52/53 layouts, CCCR/FBR/CIS semantics and function
  enable. M1 adds deadlines, cancellation, bounds, duplicate rejection and errors.
- [Calico TMIO](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/tmio.c)
  supplies the short-transfer 16-bit PIO path and odd-byte handling. The M1 command
  engine also follows Calico tmio_regs.h's warning about corrupt 32-bit writes:
  all TMIO writes are 16-bit, including ordered low/high halves of word registers.
  Word reads are allowed; the passing ARM9 storage implementation is unchanged.
  The M1 command
  bits are checked at target compile time against pinned libn3ds definitions.
  SDIO byte-mode transfers do not issue automatic CMD12. Block mode is not yet
  implemented or advertised; mailbox transport is outside this payload.
- [Calico Atheros diagnostics](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/ar6k/ar6k_dev.c)
  establishes vendor 0x0271, device families 0x0200/0x0201, chip-ID register 0x40ec,
  READ-address window 0x47c and data window 0x474. Set address bytes 1–3, then byte
  0 to initiate a target read. The implementation permits only this fixed register.
  A nonzero chip ID is an observation, not a match to a supported firmware profile.
- [Calico DSi integration](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/nds/arm7/wifi.twl.32.c)
  uses DSi-specific MCU reset, DMA and threads. These are not native 3DS glue. Its
  retained-firmware warm-start policy is inappropriate for this cold-boot test.
- [Android-Eclair-3DS manifest](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/MANIFEST.tsv)
  identifies Linux base 7071ec29fd3ebd55d00a70cb6482e98d4702c5f2.
  The [pinned patch](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/linux.diff)
  actively selects CONFIG_ATH6K_LEGACY=m in nintendo3ds_defconfig. The reviewed
  ctr_sdhc_probe/recovery changes drive GPIO3_DATA2 low for 100 ms, high for 50 ms;
  the DTS maps that line at 0x10147028. ctr_sdhc_reset selects the 16-bit FIFO with
  both alternative word-FIFO controls zero. The selected legacy common_drv.c has
  the same diagnostic-window ordering as Calico. These checks concern M1 only;
  the NWM upload and extraction workflow still require a separate M2 audit.
- [Linux SDIO CIS parser at the same base revision](https://github.com/torvalds/linux/blob/7071ec29fd3ebd55d00a70cb6482e98d4702c5f2/drivers/mmc/core/sdio_cis.c)
  confirms that a zero link/length is not a generic format error and that a link
  of 0xff ends a chain. Known tuple decoders impose their own minimum lengths.
  Pinned Calico likewise skips empty unhandled tuples. M1-002 applies those
  semantics to the existing bounded parser, retaining MANFID/FUNCE length and
  duplicate checks. This file is GPL-2.0-or-later; no Linux code is copied/linked.

The developer-index search returned no useful initialization evidence; conclusions
above use the pinned source files, not search snippets or README compatibility
claims. Calico algorithms carry ZPL-2.1 notices in licenses/calico.txt and source.
Local driver changes are GPL-3.0-or-later; libn3ds retains its GPL notices. No Linux
source was imported: its kernel portions are GPL-2.0, distinct from that reference
repository's Apache-2.0 root license. Normal builds use no reference checkout or
network fetch. dependencies.json records revisions and the Linux patch digest.

## Ownership and interfaces

ARM11 core 0 owns the entire M1 probe in application context. The MMIO adapter is
restricted to physical TMIO2 at 0x10122000 and enumerated register offsets/widths.
It does not call TMIO_init(), map controllers, or touch TMIO1/TMIO3 on ARM9. The
pinned TMIO_C2_MAP=0 mapping is enforced by a compile-time assertion. GIC IRQs
64/65 and radio controller interrupts stay disabled; status is polled with the
independently running M0 private timer. No radio ISR, DMA, shared DMA buffer, host
adapter or new allocation is linked into the runtime.

SdioIo callbacks, context and SdioResult are borrowed until sdio_probe returns. Buffers
are static or bounded stack data and never outlive their transaction. Register
writes use a native data-synchronization barrier. The existing ARM9 filesystem and
its IPC/cache handling are unchanged. Local UI/time/input is serviced in every
hardware wait; B cancels and START requests cancellation then ordinary shutdown.
A failed/cancelled transfer ends the probe, retaining its status before cleanup.

The SDIO builder checks function <=7, 17-bit addresses and size 1..512. Incrementing
transfers cannot cross the SDIO address space; fixed-address construction is also
host-tested. The actual M1 payload performs only three single-block byte-mode
CMD53 transfers, of 3, 1 and 4 bytes. It keeps the bus at one bit and 261,827.984 Hz
(HCLK 67,027,964 /256), and leaves function/card interrupts disabled. The FIFO is
16-bit PIO; the high byte of an odd final word is padded/discarded without reading
past a buffer. PIO byte counters track bytes moved through the FIFO separately
from fully completed data commands; a missing DATA_END never becomes success.

## Operational writes and read limits

| Destination | Allowed operations / rationale |
| --- | --- |
| GPIO3_DATA2 bit 0, via pinned GPIO_ATHEROS_NRST | Assert reset, release for enumeration, assert on completion/error/cancel. Existing helper preserves other bits and uses the documented 16-bit register. |
| GPIO2_DATA2 bit 0, via GPIO_WIFI_IFACE_SEL | Select the Atheros SDIO interface while reset is asserted. |
| Radio TMIO only | Mask interrupts, reset that controller, select port 0, set one-bit options and /256 clock, disable DMA/32-bit FIFO, issue commands and acknowledge W0C status without RMW. Clock off and controller reset during cleanup. |
| SDIO function 0 CCCR IOEx (0x02) | Write exactly 2 after a recognized vendor/device with one function; poll IORx for function 1. No writes for an unsupported card. |
| Function 1 0x47d..0x47f then 0x47c | CMD53 writes the constant address 0x000040ec to the volatile READ-address window. This initiates a target register read, not a target memory write. |
| Function 1 0x474..0x477 | CMD53 read of chip ID. No generic diagnostic/memory interface is exposed. |

CFG11_WIFI_POWER is not changed: the pinned native scaffold says it gates the MP
registers, not radio power, and the reviewed Linux enumeration uses the GPIO line.
There is no attempt to override an undocumented power-control register. The
terminology reset versus power-enable for GPIO3_DATA2 differs between donors; M1
records the controlled line sequence without claiming proof of internal power state.

Safe observations: host port/revision, response/status/error; CCCR revision, SD
revision, enable/ready/IRQ/bus/capability bytes; common CIS; up to seven FBR records;
and the allowlisted chip-ID register. The write-only CCCR abort register is not
read. CIS pointers must be in 0x1000..0x1ffff; an unsupported pointer fails with its
value preserved. CIS walking is limited to 1024 address bytes and 64 tuples. NULL
and END are handled without a fabricated length byte; a link of 0xff also ends
the chain. Empty unhandled tuples consume their two-byte header and advance.
Short MANFID/FUNCE, duplicate MANFID/FUNCE, absent MANFID and truncated/out-of-range
content return errors. Header fetches also respect the byte budget. Unknown
tuples are skipped with checked arithmetic; no untrusted strings are logged.
Numeric evidence retains the last header (address/type/length with validity bits),
header count, empty-entry count and first empty entry's address/type. No raw CIS
or manufacturer strings, calibration, credentials or other SD content is dumped.

No BMI command, firmware/profile selection, EEPROM/calibration read/write, target
RAM upload, host-interest write, radio firmware execution, scan or network traffic
occurs. BMI target information remains explicitly NOT_QUERIED. M1 proves only the
reported identification layer when the operator's hardware results arrive.

## Deadlines and experiment

Command idle/response/FIFO/data completion share a 250 ms deadline. OCR and function
readiness have at most 100 commands plus a 1 s polling window; any last in-flight
command is still limited by the command deadline. The entire probe has an 8 s
clock deadline. Every error/cancel after radio setup holds the radio in reset,
stops the radio clock, masks interrupts and resets only that host. There is one
attempt per boot, no automatic recovery retry. Missing-controller/unsupported-model
checks return before radio setup. The SD fixture is re-read afterwards, including
on ordinary radio errors. Logging requires both SD checks to pass.

The 100 ms low /50 ms high reset sequence and 1 ms initial clock settling period
are source-derived conservative choices, not specifications or results from this
console. M1-001 asked whether they produce stable IDs in three direct cold launches.
If a check fails, preserve the last command/status/elapsed time and stop; do not
vary clocks or reset writes blindly. Failure-path host tests do not validate
hardware timing, SD fault recovery or electrical isolation.

## M1-001 failure and M1-002 experiment

The archived [M1-001 log](../tests/hardware/M1-001.log) names the issued build;
the SD payload matched its FIRM hash. It records OCR 90ffff00, CCCR 11,
one function, common CIS 001000,
MANFID 0271:0201 and F0 maximum block size 2048. Then CIS_FORMAT stops the probe
after 38 commands, before any CMD52 write or CMD53 transfer. Both 513-byte SD
fixture checks pass and the radio is quiesced. This is a failed M1 gate with
useful partial enumeration evidence, not a chip-ID or cold-repetition pass.

The cause is inferred from the exact source path and log: the last CMD52 read
argument 00204e00 addresses 0x1027, and R5 00001000 contains data byte zero.
Since MANFID and FUNCE were already decoded, the remaining CIS_FORMAT path is
the blanket zero-length rejection. The old log did not record the tuple ID or
preceding bytes. The host regression therefore uses a **synthetic** empty tuple
at 0x1026/0x1027; it is not presented as a captured card dump. It failed on the
old parser and passes after the correction. Additional cases retain required
identity validation, bounded empty chains, end-marker handling and byte limits.

M1-002 requested one cold launch to verify this correction and observe the first
empty tuple. No GPIO, power, clock, host-controller or diagnostic-window sequence
changes were included.

The [M1-002 log](../tests/hardware/M1-002-run-0.log) records the empty tuple type
14 at 001026, END at 001028, successful function enable/readiness and chip ID
0d000001. All three byte-mode CMD53 transfers completed (4 PIO bytes written,
4 read); both SD fixture reads pass, the radio is quiesced, and M1 READY has
result 0. The SD payload hash matched m1-debug-fcb5b7f91b69. The operator confirms
full power-off/direct Luma launch without HOME Menu, LOG CLOSED 0, START shutdown
and unchanged normal boot. No full CIS dump or firmware profile is inferred.

M1-003 requests two additional cold launches of this same binary to verify stable
identity and storage behavior. Three passing cold launches are required before
M1 can pass; do not proceed to M2 on the single-run result.

## Concurrency decision

Choose one ARM11 event loop and lwIP's raw API (NO_SYS=1) for the next integration,
with bounded queues and timers serviced in application context. Calico's existing
threaded controller/IRQ/WPA calls cannot simply be linked or replaced with no-op
locks. M1's finite startup probe pumps UI and returns before any network service
runs. M2 transport will need explicit event/state progression; M3 security and
TCP/IP must preserve ownership and callback context. This is not a socket port.
If that adaptation proves larger/riskier than a real scheduler port, revisit this
decision with evidence before implementing FTP, not with fake blocking behavior.

## M4-004 operational clock (hardware pending)

The M4-003 log measured 30.3 kB/s aggregate PIO traffic against the one-bit /256
raw ceiling of 32.7 kB/s. M4-004 retains /256 enumeration, firmware upload and scan,
then calls a fixed data-clock transition before association on the known profile.
The M1 callback independently requires vendor 0271/device 0201/chip 0d000001,
valid identity, a non-low-speed card and CIS FUNCE speed >= 67,027,964/16 Hz.
Reserved TRAN_SPEED fields or insufficient rates stop at CLOCK_UNSUPPORTED.
No arbitrary frequency or width setter is exposed. Unknown cards never switch.

Provenance: pinned Calico 81b75e314d57ed1784545e28554e567f26f572f1
source/dev/sdio.c lines 162–198 obtains FUNCE max_tran_speed and applies the
low-speed override; source/dev/tmio.c lines 555–570 supplies unit/multiplier
encoding and lines 351–362 supplies disable-old/divider/enable ordering.
Pinned libn3ds ccbb6a94d60bea2e6a1901263251636b192bad3f
include/drivers/tmio.h defines the 67,027,964 Hz clock and /16 encoding 0004.
The native adapter compile-time checks both. No Linux source is imported.

The transition waits for controller idle with the existing independent 250 ms
command deadline and local cancellation. It writes 0040, 0004, 0104 as 16-bit
values, reads clock control back, and performs read-only CCCR enable/ready checks.
No speculative register bits, high-speed enable, power-save, width, DMA or block
mode changes. A failed check stops through the existing radio-reset/clock-off
cleanup. There is no retry or silent fallback. Successful transition is one-shot;
logs retain CIS raw speed, decoded maximum, selected frequency/register and checks.
The fixed /16 frequency is a conservative experiment, not a hardware pass or a
claim that the card's maximum rate is validated. No extra settling delay is
invented: donor uses the ordered writes; its 1 ms delay applies to CMD0 only.

Host tests exercise the actual M1 transition, exact write order, /16 CMD52/CMD53,
repeat rejection, unsupported identity, reserved/insufficient CIS rates, low-speed
flag, busy timeout, cancellation, failed readback, missing response and lost-ready
state. They assert controller/radio cleanup after every failure. Electrical
integrity and throughput still require the artifact-specific M4-004 test.

## M4-005 four-bit transition (hardware pending)

M4-004 verified 4.19 MHz one-bit operation at 249.0 KiB/s with file hashes and GTK.
M4-005 retains that clock and adds a one-shot data_width callback after successful
M2 readiness and the data_clock callback. Only the known AR6014 identity and a
verified data clock proceed. CCCR reads 07/08/04 must show one-bit, normal-speed
capability and disabled interrupts. Unknown/low-speed/IRQ-enabled states stop.

Pinned Calico sdio.c (81b75e314d57ed1784545e28554e567f26f572f1), lines 178–215,
uses four-bit for normal-speed cards, selects CCCR 07 bits 1:0 = 2 and clears CCCR
08 bit5 (E4MI: four-bit block-gap interrupts unsupported by TMIO). Here, unrelated
CCCR bits including pull-up control are preserved. E4MI is only written if set,
then the entire byte is read back. The card-width CMD52 write/readback precedes
an idle check and the host option bit15 clear. CMD52 uses CMD, not the data lines;
no CMD53 may occur while the widths differ. The native host bit definition is
compile-time checked against pinned libn3ds OPTION_BUS_WIDTH1/4. Timings, clock,
PIO/FIFO access width, DMA, block mode and interrupts remain unchanged.

Readback of both sides is mandatory. A cancellation or error at any step resets
and stops the session, with no retry or fallback through a partially switched
bus. Logs preserve CCCR before/after, host option and width verification. The
bus_width field means the last fully verified configuration; on partial failure
use the separate actual readback fields. Register agreement is not proof of
physical DAT1–3 integrity: full-size ICMP and hashed FTP provide that test.

Host tests cover the actual coordinated transition, preserving pull-up and
capability bits, clearing enabled E4MI, unchanged one-bit startup, matched widths
for CMD53 odd/even lengths 1..512, repeat rejection, card/host readback failure,
stuck E4MI, R5 error, missing response and cancellation after card-side switch,
and no-clock/low-speed/stale-width/IRQ-enabled guards. Cleanup is required in all
cases. Current target stays Old 3DS XL only. Physical operation remains pending.
