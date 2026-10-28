# Radio bootstrap and transport

The native radio implementation lives in `source/radio/`; SD loading is in
`source/arm11/radio_firmware.c`. [SDIO](SDIO.md) supplies bounded device access,
and [network integration](NETWORK.md) consumes authenticated data frames.

## Profile and provenance

The sole profile is `ar6014-nwm-11264` in
[firmware-profiles.json](../config/firmware-profiles.json). The public manifest
generates a C header; no private firmware becomes a compilation input. Firmware
loading uses reference fingerprints as advisory warnings, permits bounded valid
main firmware sizes and supports NAND extraction; see [firmware policy](FIRMWARE.md).
Identity, layout, bounds and compression validation still precede target upload.


Primary code references are pinned:

- [Calico 81b75e3, ar6k_bmi.c](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/ar6k/ar6k_bmi.c),
  [ar6k_htc.c](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/ar6k/ar6k_htc.c),
  [ar6k_dev.c](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/ar6k/ar6k_dev.c),
  and [WMI definitions](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/include/calico/dev/ar6k/wmi.h).
  ZPL-2.1 notice is retained in licenses/calico.txt. The donor's threads and
  blocking waits are replaced by bounded, application-context polling.
- [Android3DS 3227b80, linux.diff](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/linux.diff).
  The selected `CONFIG_ATH6K_LEGACY` object is `os/linux/ar6000_drv.c`.
  Active `ar6000_ar6002_boot_firmware` at patch lines 44868–44968 supplies the
  v4 sequence. `bmi.c` supplies word padding and response-ready polling.
  WMI adaptations at 77009, 77314 and 78711 establish the two-byte header,
  16-byte MAC-first READY and full 16-byte BSS header. Discovery at 60282
  requires explicit channels. Historical type1, wrong execution-address,
  fabricated board-data, and unbounded wait experiments are excluded.
  Kernel code is a source-review reference, not imported or linked. Repository
  Apache-2.0 does not relicense kernel files; individual Atheros files carry
  their own notices. All runtime implementation here is local GPL-3.0-or-later.
- [GBATEK NWM](https://problemkaputt.de/gbatek.htm#3dsfilesmodulenwmwifidriver),
  [firmware compression](https://problemkaputt.de/gbatek.htm#dsisdmmcfirmwarewififirmware),
  [BMI](https://problemkaputt.de/gbatek.htm#dsiatheroswifibmibootloadercommands),
  and [EEPROM](https://problemkaputt.de/gbatek.htm#dsiatheroswifii2ceeprom),
  This is the author's reverse-engineering specification,
  not a hardware result for this payload. It corroborates the helper's EEPROM
  read role, tag/varint compression, and type4 heartbeat requirement.
- [TinyCrypt cf24c90](https://github.com/intel/tinycrypt/tree/cf24c907a61c01bc2c4e1ee0ae24457c27a840a2):
  unmodified SHA-256, utility source and three headers, BSD-3-Clause.
  Exact file hashes are checked on the host. No target hardware SHA wait is added.
  This is firmware integrity checking, not authentication/entropy support.

## Allowed writes and bootstrap sequence

The existing MCU-model, SDIO-identity and chip-ID guards run first. Bootstrap reads
HI+0x58 using the proven diagnostic window, and requires zero rather than
inventing a warm-reset sequence. GET_TARGET_INFO must return the 12-byte extended
format, ROM 0x2300006f and type 2, before any upload/clock write. The RAM window
is [0x520000, 0x540000); host interest begins at 0x520000.

| Order | Volatile operation | Guard / meaning |
| --- | --- | --- |
| 1 | HI+0x00 = 2 | Requested HTC protocol |
| 2 | SOC 0x180c0 OR 8; 0x40c4 OR 1; 0x4028 = 5; 0x4020 = 0 | Exact active NWM clock/sleep sequence; no generic driver reset sequence added |
| 3 | stub_data → 0x524c00; stub_code → 0x527000 | Validated layout; code padded with two zero bytes |
| 4 | BMI EXECUTE 0x927000, argument 0x527000 | Documented executable alias; bounded reply, return word logged without invented interpretation |
| 5 | LZ main → 0x524c00; LZ START 0 to flush | Main expansion, including the last zero padding byte, must end before dataset at 0x53fe18 |
| 6 | stub_data → 0x524c00 again; database → 0x53fe18 | Database is a dataset/patch descriptor, never substituted for calibration |
| 7 | HI+0x18 = dataset; +0x6c = 128; +0x74 = 0x63 | Dataset and mailbox parameters from active source; yield-limit semantics incompletely documented |
| 8 | BMI DONE | Then independently wait for board, HTC and WMI |
| 9 | Function-1 block size 128 via function-0 FBR 0x110/0x111 | Read back; CMD53 remains byte mode, one bit, original conservative clock |
| 10 | HTC connect WMI control plus four data services; setup complete | Explicit lengths and endpoint/credit validation before data service |
| 11 | WMI application-area protocol = 2 | Firmware-returned aligned RAM pointer, validated range, excluding HI and board data |
| 12 | WMI heartbeat timeout 0; channel query; passive scan setup/start | No association, security downgrade, transmit-power or regulatory override |

All target writes use fixed profile addresses or the one validated application
pointer. Diagnostic address windows are volatile access registers. No EEPROM
programming, NVRAM command, boot configuration change, flash
command, arbitrary upload or memory test is exposed.

The supplied, validated helper reads physical radio calibration. The host
does not write HI board-pointer/initialized fields. After BMI DONE it requires
the firmware's board flag 1, an aligned pointer with a 0x300-byte RAM extent,
and a version/type word with high byte 0x60, following Calico's source observation.
Only that word is read; raw board data and MACs are not dumped. A successful
flag/header check is limited evidence, not independent validation of each RF
calibration value. Any mismatch stops before scan. No replacement data or
regulatory fallback is supplied.

The Atheros tag/varint LZ validator checks bounded varints, valid prior-output
references, source consumption and total expanded length without materializing
decompressed firmware. It is separate from the extraction tool's Nintendo
backwards-LZSS decoder. Invalid streams fail before upload. Firmware remains private.

## Transport and ownership

One ARM11 application owner borrows `SdioLink` for the radio session. Synchronous
transfers retain their buffers until completion. Function-1 CMD53 uses byte mode,
1–512 bytes per command, without automatic CMD12, DMA or a radio interrupt handler.
Independent timer and local UI/input polling remain active during waits.

BMI sends at most 256 bytes, with 244-byte upload chunks. Each send consumes one
credit through a four-byte read at 0x450. Responses wait for RX_LOOKAHEAD_VALID;
commands are not blindly retried after ambiguous completion. Submitted bytes,
acknowledged commands and firmware readiness are distinct progress measures.

HTC uses a six-byte header, 128-byte transfer rounding and a 2048-byte transfer
bound. Large transfers split into byte-mode commands ending at mailbox 0's 0x1000
boundary. Padding is zeroed. RX lookahead, lengths, trailers and credit records
are validated before committing state. Returned credits cannot exceed endpoint
debt or the READY total. Firmware endpoint capacity may exceed the host table;
each assigned endpoint must still fit both limits and be unique. Length-checked
unknown records are ignored, while malformed known records fail.

Underlying TMIO commands have a 250 ms deadline. BMI credit/ordinary replies and
HTC service/credit waits use one second; helper execution uses five seconds;
board/HTC/WMI readiness uses three seconds each. Channel query uses two seconds
and passive scan twelve seconds. Bootstrap has a 45-second budget. These bound
individual attempts, not the lifetime of the FTP service or recovery loop.
See [lifecycle ownership](ARCHITECTURE.md) for shutdown and retry behavior.

## Scanning and parser rules

The channel list comes from firmware and is limited to unique valid 2.4 GHz
frequencies. The profile permits either the declared list length or one extra
16-bit word; the extra word is ignored and never added to the scan. Its meaning
is unknown. Truncated, odd, larger or duplicate lists fail. No host channel list
or regulatory fallback is substituted.

Passive scanning clears ACTIVE_SCAN, uses 200 ms dwell per channel and sends the
validated explicit channel list. Hidden SSIDs absent from beacons are not found.
WMI READY uses the profile's 16-byte Nintendo layout. BSS records require the
16-byte header, beacon fixed fields and bounded information elements. Malformed
beacons are discarded before observation. The bounded AP table deduplicates
BSSIDs; configured-profile selection uses security compatibility and signal level.
SSID and key bytes are not diagnostic output. Scanning/association alone do not
establish authenticated traffic; see [security](WPA-SUPPLICANT.md).
