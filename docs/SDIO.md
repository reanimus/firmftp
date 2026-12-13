# Native SDIO host

`source/sdio/sdio.c` implements controller-independent command, enumeration and
transfer logic. `source/arm11/sdio_native.c` binds it to the ARM11 radio controller.
`include/sdio.h` defines borrowed callback/buffer lifetimes and diagnostics.

## Ownership and hardware boundary

The native adapter uses the common retail 3DS-family radio binding without an
MCU-model whitelist. Controller, SDIO identity, chip ID and BMI target/profile
checks determine whether initialization may proceed; an unrecognized radio is
still rejected before firmware upload. The legacy `SDIO_UNSUPPORTED_MODEL`
enum value remains reserved to preserve diagnostic numbering.

The pinned libn3ds GPIO/controller definitions below describe this binding; the
pinned Android3DS reference targets New 3DS XL and supplies the reset/FIFO/bootstrap
sequence used here. This is a source-based compatibility basis, not hardware
validation of every model or support for arbitrary future register layouts.
Original 3DS XL and New 3DS XL have hardware coverage, including scoped cold-launch,
FTP and recovery checks. Other retail models remain unverified. Keep the scope
of that coverage in [release guidance](RELEASE.md), rather than
using it to prevent hardware discovery.

ARM11 core 0 owns TMIO2 at physical `0x10122000`. The native adapter does not
reinitialize ARM9's SD controllers or call the donor's global `TMIO_init()`.
The pinned `TMIO_C2_MAP=0` mapping is compile-time checked. Radio IRQs are masked;
transfers use 16-bit programmed I/O, no DMA, and application-context polling.
The application processes local input during setup delays and between commands.
During a command, polling uses the independent platform timer and controller
registers alone.

GPIO interface selection and reset use the pinned native aliases. Reset is
asserted for 100 ms and released for 50 ms before enumeration. `CFG11_WIFI_POWER`
is not repurposed: the donor describes it as gating MP registers. The reset line's
internal power semantics are not independently established. Error/cancel cleanup
asserts reset, stops the clock and resets only the radio controller.

Register access widths, barriers and write-zero-to-clear acknowledgment semantics
are preserved. Odd-length FIFO transfers pad/discard the final high byte without
reading beyond the caller's buffer. Byte counters measure FIFO movement; success
also requires DATA_END and controller completion.

## Enumeration and validation

Enumeration starts at one bit and HCLK/256 (about 262 kHz). CMD52/CMD53 builders
check function number, 17-bit address, size and incrementing-address extent.
Byte-mode CMD53 never inherits SD-memory automatic CMD12 handling.

CIS parsing limits the address range to `0x1000..0x1ffff`, at most 1024 address
bytes and 64 tuples. NULL/END and a link byte of `0xff` terminate or advance as
specified; empty unknown tuples advance normally. Required MANFID/FUNCE tuples
have explicit minimum lengths and duplicate checks. Unknown strings are not logged.

The recognized radio uses vendor/device `0271:0201` and chip ID `0d000001`.
Diagnostic reads write address bytes 1–3 then byte 0 to the `0x47c` read window,
then read `0x474`; chip ID is at target `0x40ec`. This fixed identification access
is not a network-visible arbitrary memory interface. Firmware bootstrap applies
additional target/profile checks before uploading; see [radio](RADIO.md).

## Operational clock and width

After bootstrap/scanning, the known profile switches to HCLK/16 (about 4.19 MHz).
The transition checks identity, FUNCE speed and normal-speed capability, waits for
idle, disables the old clock, sets the divider, enables it and verifies readback.
CCCR enable/ready state is checked afterward. Unknown, low-speed or insufficiently
rated cards fail instead of trying an arbitrary clock.

Four-bit operation follows a verified clock transition. The adapter reads CCCR
bus/capability/IRQ state, selects width 2 in CCCR 0x07 and clears E4MI in 0x08
when necessary. Unrelated bits, including pull-up control, are preserved. Card
readback precedes host width change; no CMD53 occurs while the widths differ.
A partial transition fails through reset cleanup rather than an unverified fallback.
Controller and card readback are necessary checks, not proof of electrical integrity.

The 250 ms command deadline starts after the application callback returns and
covers initial BUSY, response, FIFO, DATA_END and final BUSY. A slow TLS handshake
step or UI refresh cannot consume that budget. Local cancellation during a
command waits for completion or timeout. The identification, bootstrap and
finite service deadlines include application work and remain active during
controller polling. OCR and function readiness also have bounded polling
counts and windows. Healthy service itself is unlimited.

## Source provenance

- Pinned libn3ds [register layout](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/include/drivers/tmio.h),
  [controller mapping](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/include/drivers/tmio_config.h), and
  [GPIO aliases](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/include/arm11/drivers/gpio.h)
  define native access and ownership. Its unfinished Wi-Fi driver is not linked.
- Calico [SDIO](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/sdio.c),
  [TMIO](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/tmio.c), and
  [Atheros access](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/ar6k/ar6k_dev.c)
  establish speed decoding, width/clock ordering and diagnostic-window semantics.
- The pinned Android3DS [Linux patch](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/linux.diff)
  supplies the native reset/FIFO sequence. The Linux [CIS parser](https://github.com/torvalds/linux/blob/7071ec29fd3ebd55d00a70cb6482e98d4702c5f2/drivers/mmc/core/sdio_cis.c)
  corroborates tuple-length handling. Linux is a source reference, not linked code.

[References](REFERENCES.md) records licenses and reuse boundaries. Synthetic host
controller tests check parsing, ordering, timeout and cleanup behavior; hardware
support is summarized separately in [release guidance](RELEASE.md).

Host fault injection covers controller errors at the response, FIFO, data-end and
final BUSY waits for 512-byte reads and writes, including a status containing
both a completion indication and an error. Error evidence wins; transferred PIO
bytes remain distinguishable from a completed command, and session teardown
quiesces the controller. A 128-byte write test pairs a slow application callback
with delayed DATA_END, then withholds DATA_END to check the command deadline
across timer wrap. This does not emulate electrical bus faults.
