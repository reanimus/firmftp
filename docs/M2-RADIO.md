# M2 bootstrap and passive-scan experiment

Detailed source-review and experiment record. Milestone-specific pending/failure
labels below apply to those artifacts; use [status](STATUS.md), [architecture](ARCHITECTURE.md)
and [testing](TESTING.md) for current behavior and acceptance limits.

M2-001 is **HARDWARE_FAIL** on the operator's Old 3DS XL / Luma3DS 13.4.
Five confirmed cold launches verified the profile, BMI identity and initial
bootstrap/board checks, then rejected the first HTC message. All five passed
both SD checks, reset cleanup, log closure, shutdown and normal boot. The same
M1 probe identified the device in each run, covering the deferred repetition
target across builds. M2-003 subsequently passed HTC/WMI readiness and five
service connections on one confirmed cold launch. M2-005 now passes scanning on
one reported cold launch: 13 channels, 26 AP entries and two configured-network
matches. M2-006 adds four matching-artifact passes and completes the five-launch
gate on the documented console and AP setup. Authentication and traffic remain
unimplemented and untested.

## M2-001 failure and M2-002 diagnostic

The five archived logs consistently report 198 BMI commands, helper result 0,
43865 submitted payload bytes, expansion size 55143, board flag 0→1 and pointer
00520e00. One HTC packet was read and none transmitted; HTC_FORMAT at HTC READY
WAIT followed at 1780.536–1780.599 ms. Neither the lookahead/header nor READY
fields were recorded, so the specific rejecting condition is unknown. See
[M2-001.result.json](../tests/hardware/M2-001.result.json).

M2-002 adds a validation-rule name on screen and in the log. It records the
lookahead, six-byte HTC framing metadata, decoded payload length, and the
control-message ID on endpoint 0. Only a correctly framed endpoint-0 READY
message (ID 1, at least eight payload bytes) supplies candidate credit count,
credit size and maximum endpoints. Validity flags distinguish observed fields
from unavailable values; diagnostics reset for each received frame. No raw body,
SSID, MAC, firmware or calibration bytes are retained in the log.

This revision preserves the existing acceptance rules, transfer addresses,
bootstrap writes and deadlines. Synthetic host cases exercise header mismatch,
invalid flags/trailer/endpoint, truncated and extended READY lengths, unknown
message ID, and out-of-range READY fields. They are candidate failures, not a
reconstructed hardware packet. One new cold launch should identify the rejected
rule. M2-002 subsequently identified READY_ENDPOINTS; the same cause in M2-001
is inferred from its matching stage/counters, not from a missing packet capture.

## M2-002 result and M2-003 correction

[M2-002](../tests/hardware/M2-002.result.json) records a matching lookahead/header
00100200: endpoint 0, trailer flag set, 16 bytes after the header, of which eight
are trailer. The decoded eight-byte READY has ID 1, 10 credits, credit size 1544,
and maximum endpoints 22. Framing, trailer and the other READY checks pass. Only
the incorrect requirement `maximum <= RADIO_ENDPOINTS` rejects the message.

The maximum is firmware capacity, not the size of the host's required table.
The pinned Linux `HTCWaitTarget` consumes READY separately from
`HTCConnectService`, which checks the actual assigned ID against `ENDPOINT_MAX`
before indexing. Calico similarly does not reject a large advertised maximum.
M2-003 retains eight host slots and five requested services. READY must advertise
at least six endpoints; each actual assignment must be nonzero, below both
the advertised maximum and eight, unused, and have a bounded message size.
RX endpoint and credit-report bounds remain unchanged. No memory is allocated
from the advertised count. Unsupported assignments stop at HTC_SERVICE and
record only public service/status/endpoint/size fields.

The regression using the observed READY values fails before the correction.
Its header matches the logged metadata, but the trailer is synthetic because
the log did not retain trailer bytes. Tests also exercise the highest host slot,
larger advertised capacities, reserved/out-of-table/out-of-target and duplicate
assignments under sanitizers. M2-003 subsequently confirmed service connection
and WMI readiness, then stopped before scanning.

## M2-003 result and M2-004 channel diagnostics

[M2-003](../tests/hardware/M2-003.result.json) passes HTC READY, assigns services
0100–0104 to endpoints 1–5, then accepts the 16-byte WMI READY: version 230000eb,
subversions 2/3 and PHY 2. It reads 10 HTC packets and sends eight. Channel query
reply 000e has a 30-byte body, rejected as CHANNEL_LIST at 1868.918 ms. Both SD
checks and radio cleanup pass; the operator confirms cold/direct-Luma procedure,
LOG CLOSED 0, START shutdown and normal boot. No scan command was sent.

Calico's pinned `Ar6kWmiChannelList` and the pinned Linux patch's
`WMI_CHANNEL_LIST_REPLY` both describe a reserved byte, a count byte and
little-endian MHz words (Linux patch lines 35497–35503, decoder 78018–78029).
The local decoder already follows that layout. The logged size alone cannot
establish the actual count, values or failed rule; no alternate byte order,
host channel fallback or wider regulatory set is justified by this evidence.

M2-004 preserves the decoder's acceptance rules and all radio operations. A fixed
`RadioChannelDiagnostic` distinguishes STATE, HEADER, COUNT, LENGTH, FREQUENCY and
DUPLICATE. It retains actual/expected body sizes, the two format-header bytes,
and only the offending frequency/index when present. Flags distinguish observed
fields from absent fields. It resets on each channel reply, ignores unrelated
message bodies, and never logs raw WMI payloads, MACs or SSIDs. Channel tables
still commit only after the entire reply validates. The named rejection appears
on screen, and the log prompt is moved so it does not overwrite that line.

Host fixtures distinguish candidate explanations using a synthetic 30-byte body;
they do not reconstruct the unknown hardware fields. Boundary/duplicate/privacy
cases and targeted channel fuzz inputs run under ASan/UBSan. The next experiment
was one cold launch to capture the precise failure, not five repeated failures.

## M2-004 result and M2-005 bounded surplus-word handling

[M2-004](../tests/hardware/M2-004.result.json) identifies LENGTH: header byte 0
is zero, declared count is 13, body length is 30, and required length is 28. The
parser stops before reading any frequency. HTC/WMI readiness, five service
connections, both SD checks and radio cleanup repeat. The operator reports Done
to the cold/save/exit/normal-boot/remount request; those individual checkpoints
were not separately reconfirmed for this run. The log is 4622 bytes, SHA-256
`f0b9b47cc4fb228a890ab1d47cdf08c7580d635a3b6e6b4496cb54c918c406f2`.

Calico's pinned `ar6k_wmi.c` consumes exactly `num_channels` entries. The pinned
Linux `wmi_channelList_reply_rx` passes `numChannels` to `ar6000_channelList_rx`,
which copies exactly that many words. Neither requires the body to end at the
last declared entry. These receivers establish count-based interpretation; their
missing input bounds are not imported. The observed extra word could be spare
storage or padding, but its contents and purpose are **unknown**. The same
cause in M2-003 is inferred from its matching stage/length/counters.

M2-005 allows exactly the required body or required+2 bytes for the selected
profile. The surplus word is neither interpreted nor added to the accepted list.
Count bounds, complete declared entries, 2.4 GHz frequency validity, uniqueness,
state and transactional commit checks remain. Odd, truncated and larger trailing
lengths fail. No fallback channel list or regulatory change is introduced.
Scanning still uses only the validated firmware-declared list and the existing
passive command sequence.

The regression reproduces the logged count/length with **synthetic frequencies
and tail contents**: old code fails, corrected code completes the fake-link scan
using exactly 13 entries. A channel-14 value in the surplus word is excluded;
invalid/duplicate declared entries still fail. Accepted frequencies are now
logged as bounded public numbers. `WMI_CMD_ERROR_EVENT` (Linux patch lines
35748–35752) supplies only command ID and error code, with a presence flag for
truncation. Every such event still stops the session. No raw event bodies,
network identities, calibration or keys are logged. M2-005 subsequently validated
the real declared list and completed scanning, as recorded below.

## M2-005 scan pass and M2-006 repeatability result

[M2-005](../tests/hardware/M2-005.result.json) reaches SCAN COMPLETE and M2 READY
on `m2-debug-9036ad596d8c`. The same 30-byte reply declares 13 entries, now accepted
as 2412–2472 MHz in 5 MHz steps. Only those declared entries reach the scan
command; the extra word's contents and meaning remain unknown. The scan records
55 BSS events, 26 deduplicated AP entries, no overflow and two configured-SSID
matches at 2412/2462 MHz, RSSI -47/-48. The privacy/RSN bits are 3, which reports
presence only and does not establish a negotiated security mode.

All four firmware digests pass; BMI is 2300006f/type 2, WMI 230000eb with fields
2/3 and PHY 2. Endpoints 1–5 connect, all 10 credits are available at completion,
and every endpoint debt is zero. There are 73 RX and 11 TX HTC packets; these
transport counters are not measurements of over-the-air transmission. Four
unknown events were counted without capturing raw bodies. M2 elapsed time is
4554.599 ms; PASSIVE SCAN to SCAN COMPLETE is 2676.345 ms. Both SD checks and
radio cleanup pass. The operator reports completion of the requested cold/save/
exit/normal-boot procedure; no separate per-check confirmation or photo was
provided. The saved log predates its own final close and shutdown.

The operator's network has two TP-Link Omada EAP660 access points in WPA2/WPA3
mixed mode. These results verify discovery only; association, authentication,
WPA2/AES selection and IP traffic are still untested.

[M2-006](../tests/hardware/M2-006.result.json) supplies four further reported
full power-off launches of the same artifact. Each reaches M2 READY with the
same identities, firmware digests, 13 channels and two configured-network
matches. Both SD checks and radio cleanup pass, all 10 credits are available
and endpoint debts are zero. New M2 elapsed times are 4555.008, 4505.380,
4505.708 and 4554.594 ms; scan stages are 2676.775, 2626.987, 2627.376 and
2676.305 ms. The operator's Done reports completing the requested cold/direct-
Luma/no-HOME, log-close, shutdown and normal-boot steps; these are operator
observations, not facts recoverable from a log assembled before final close.

The AP table contains 30, 30, 32 and 32 entries. The last two runs count 7 and
1 observations of an unseen BSSID after reaching the 32-entry limit. Such
observations can repeat; the count does not establish a total of distinct APs.
The source bounds writes and retains configured-network matches at capacity;
the existing decoder tests cover that behavior. Both known-network matches
remain in all four logs. Unknown-event counts are 4, 4, 5 and 5; no command error
is reported. These counters and the raw sanitized logs are retained in evidence.

M2-005 and M2-006 together satisfy the five-consecutive-cold-launch gate on the
documented setup. No further scan repetition is requested. The original artifact
and source bundle remain preserved; M3 still needs authentication and IP work.

## Profile and provenance

The sole profile is `ar6014-nwm-11264` in
[firmware-profiles.json](../config/firmware-profiles.json). The public manifest
generates a C header; no private firmware becomes a compilation input. The
original M2 artifact required four exact sizes/digests. Current firmware loading
uses reference fingerprints as advisory warnings, permits bounded valid main
firmware sizes and supports NAND extraction; see [firmware policy](FIRMWARE.md).
Identity, layout, bounds and compression validation still precede target upload.
The sequence below is the historical M2 source/experiment record.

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
  retrieved 2026-10-07. This is the author's reverse-engineering specification,
  not a hardware result for this payload. It corroborates the helper's EEPROM
  read role, tag/varint compression, and type4 heartbeat requirement.
- [TinyCrypt cf24c90](https://github.com/intel/tinycrypt/tree/cf24c907a61c01bc2c4e1ee0ae24457c27a840a2):
  unmodified SHA-256, utility source and three headers, BSD-3-Clause.
  Exact file hashes are checked on the host. No target hardware SHA wait is added.
  This is firmware integrity checking, not M3 authentication/entropy support.

## Allowed writes and bootstrap sequence

The existing MCU-model, SDIO-identity and chip-ID guards run first. M2 reads
HI+0x58 using the proven diagnostic window, and requires zero rather than
inventing a warm-reset sequence. GET_TARGET_INFO must return the 12-byte extended
format, ROM 0x2300006f and type 2, before any upload/clock write. The RAM window
is [0x520000, 0x540000); host interest begins at 0x520000.

| Order | Volatile operation | Guard / meaning |
| --- | --- | --- |
| 1 | HI+0x00 = 2 | Requested HTC protocol |
| 2 | SOC 0x180c0 OR 8; 0x40c4 OR 1; 0x4028 = 5; 0x4020 = 0 | Exact active NWM clock/sleep sequence; no generic driver reset sequence added |
| 3 | stub_data → 0x524c00; stub_code → 0x527000 | Exact hashes; code padded with two zero bytes |
| 4 | BMI EXECUTE 0x927000, argument 0x527000 | Documented executable alias; bounded reply, return word logged without invented interpretation |
| 5 | LZ main → 0x524c00; LZ START 0 to flush | Main expansion, including the last zero padding byte, must end before dataset at 0x53fe18 |
| 6 | stub_data → 0x524c00 again; database → 0x53fe18 | Database is a dataset/patch descriptor, never substituted for calibration |
| 7 | HI+0x18 = dataset; +0x6c = 128; +0x74 = 0x63 | Dataset and mailbox parameters from active source; yield-limit semantics incompletely documented |
| 8 | BMI DONE | Then independently wait for board, HTC and WMI |
| 9 | Function-1 block size 128 via function-0 FBR 0x110/0x111 | Read back; CMD53 remains byte mode, one bit, original conservative clock |
| 10 | HTC connect WMI control plus four data services; setup complete | No data frames are transmitted; explicit lengths, endpoint/credit validation |
| 11 | WMI application-area protocol = 2 | Firmware-returned aligned RAM pointer, validated range, excluding HI and board data |
| 12 | WMI heartbeat timeout 0; channel query; passive scan setup/start | No association, security downgrade, transmit-power or regulatory override |

All target writes use fixed profile addresses or the one validated application
pointer. Diagnostic address windows are volatile access registers. No EEPROM
programming, NVRAM command, NAND read/write, boot configuration change, flash
command, arbitrary upload or memory test is exposed.

The supplied, hash-verified helper reads physical radio calibration. The host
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
backwards-LZSS decoder. Source-derived restrictions may reject this console's
stream; a rejection is investigated, never bypassed. Firmware remains private.

## Transport, ownership, and deadlines

`SdioLink` is borrowed only inside a continuation before M1's unconditional cleanup.
One ARM11 application owner operates it. Each synchronous transfer retains its
buffer through completion. Function 1 CMD53 supports 1–512 bytes, incrementing
address, no automatic CMD12, no DMA or interrupt handler. Radio IRQs stay masked;
the independent timer and input/UI pump continue during polling.

BMI sends at most 256 bytes, with 244-byte upload chunks. Each send consumes one
credit through a four-byte read at 0x450; only the low counter byte decrements.
Responses are 4–128 bytes and wait on RX_LOOKAHEAD_VALID before reading. No command
is blindly retried after ambiguous completion. The upload-byte counter means
submitted unpadded payload bytes, not target acknowledgement or verified execution.
The next BMI credit/reply and later handshakes provide separate progress evidence.

HTC uses a six-byte header with payload length excluding the header, and transfers
rounded to 128 bytes, at most 2048. Larger transfers split into <=512-byte byte-mode
commands, ending at mailbox 0's 0x1000 boundary. TX padding is zeroed. RX lookahead
must match the actual header. Trailer lengths, credit pairs and lookahead records
are checked before credit state commits. Returned credits cannot exceed endpoint
debt or the READY total. Endpoint 0 setup traffic is not charged to WMI credits.
Unknown length-checked trailer records/events are counted/ignored; malformed
known messages, target errors or unsolicited state transitions stop the session.

| Wait | Deadline |
| --- | ---: |
| Underlying TMIO command | 250 ms |
| BMI credit / ordinary reply | 1 s |
| Helper execution reply | 5 s |
| Board, HTC READY, WMI READY | 3 s each |
| HTC service reply / WMI credit | 1 s |
| Channel list | 2 s |
| Passive scan completion | 12 s |
| Entire M2 continuation | 45 s |
| M1 enumeration plus continuation backstop | 60 s |

These are conservative experimental deadlines, not established device timing
limits. Timers are wrap-safe with bounded frequency multiplication. B cancels;
START cancels then exits. No wait uses WFI or depends on the missing interrupt.
M1 always asserts radio reset, disables its clock and masks its controller at
completion, including errors. SD is checked again only after that cleanup.

## Passive scan and evidence limits

The channel list comes from WMI, limited to unique valid 2.4 GHz frequencies.
Unexpected, duplicate, oversized or empty lists fail; no host channel table is
substituted. ACTIVE_SCAN is clear, no probe SSID is programmed, passive dwell is
200 ms per channel, and an explicit channel list is sent. M2-005/006 completed
this sequence and found the known network in five reported cold launches. No on-air
capture proves the absence of transmitted frames; the command configuration is
the evidence for passive intent. A passive scan requires a broadcasting AP to
match its SSID. It does not test association,
WPA2 negotiation, IP connectivity, or data transfer.

WMI READY is strictly the profile's 16-byte Nintendo format. BSS records require
the full 16-byte header, 12-byte beacon fixed fields and bounded IEs. SSID bytes
are compared locally to the private config, never logged/displayed. A fixed
32-entry table deduplicates BSSIDs and retains a matching target even if other
entries filled it first. Logs report only index, frequency, RSSI, privacy/RSN
presence and match bit; the bits do not certify a security mode. Overflow and
unknown-event counters remain visible. Firmware versions and hashes are public
profile data. No packet contents, MACs, raw SSIDs or key material are logged.

Successful source review, host simulation and a build are **not hardware passes**.
M2-005/006 provide five successful reported cold launches and five matching logs;
this physical-console evidence establishes the M2 pass for the documented setup.
