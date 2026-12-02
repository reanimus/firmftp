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
  their own notices. All runtime implementation here is local GPL-3.0-only.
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

The controller, SDIO-identity and chip-ID guards run first. Bootstrap reads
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
| 12 | WMI heartbeat timeout 0; channel query; directed scan setup/start | No association, security downgrade, transmit-power or regulatory override |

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
and each scan pass twelve seconds. Bootstrap has a 45-second budget. These bound
individual attempts, not the lifetime of the FTP service or recovery loop.
See [lifecycle ownership](ARCHITECTURE.md) for shutdown and retry behavior.

## Best-effort stream wire format

`CREATE_PSTREAM` (`0x0005`) carries a **63-byte** body. Its final fields are
traffic class at 56, direction at 57, receive queue at 58, traffic type at 59,
voice power-save capability at 60, TSID at 61 and user priority at 62. The
64-byte C structure's tail padding is not part of the command. The session
uses the native implicit best-effort tuple: inactivity interval 5000 ms at
offset 8, TSID `0xff`, and other fields zero. WPA, WEP and Open use the same
builder, with their existing authentication/key ordering.

**SOURCE_REVIEWED:** the pinned Calico `ar6kWmiCreatePstream()` explicitly sends
`sizeof(Ar6kWmiPstreamConfig) - 1`. The private NWM image identified in
[native ordering provenance](WEP-NATIVE-ORDER.md) independently
confirms the boundary: its builder at `0x135664` allocates, sizes and copies
63 bytes at `0x1356b6`–`0x1356d6`. Its implicit-stream helper at `0x118784`
uses the 5000 ms/TSID `0xff` tuple. No private firmware/disassembly is included
in the source or bundle.

The host session fixture checks the exact wire length and fields for WPA,
WEP and Open. Correcting the former 64-byte body fixes a confirmed protocol
mismatch, but does not eliminate the reconnect target error. In guarded New
3DS XL/Pi comparisons after three completed rekeys at 30-second intervals,
the original 64-byte variant passed; the corrected 63-byte variant both passed
and failed. Console logs confirm the build and rekey count. The corrected
failure still reports command 0005 with 63 bytes, message 2 submitted,
`RADIO_TARGET_ERROR` (23), `count_status=01`, and no supplicant error. Its
wireless capture shows repeated message 1 without message 2. Cleanup was clean
and shutdown was logged. Thus **HARDWARE_PASS** applies to successful scoped
recoveries, while **HARDWARE_FAIL** remains for intermittent recovery. These
few trials do not establish an effect on failure probability. Stream lifetime,
command ordering and polling timing are unchanged; investigate their retained
state and timing rather than treating the wire-length correction as a cure.

## Implicit best-effort stream lifetime

The live `RadioTransport` owns the implicit best-effort stream flag across
connection attempts. Submitting the exact native 63-byte CREATE tuple sets it
only after a successful mailbox write; subsequent requests for that same tuple
are idempotent until timeout. Disconnect, key deletion and rescan retain it.
Full transport initialization clears it. This is protocol bookkeeping, not a
firmware acknowledgment, and is independent of the debug recorder.

A complete four-byte `0x1007` timeout body for traffic class zero clears the flag,
including when received during scan cleanup or credit waits. Other classes and
malformed bodies do not change best-effort state. Before a non-SYNC data packet
on service `0x101`, an absent stream is recreated. The transport reserves credits
for both CREATE and data before either submission; insufficient credits still
means nothing was submitted. A successful CREATE followed by failed data TX keeps
the flag set, while the transport error follows the existing terminal policy.
SYNC markers do not create streams or change key ordering. There is no invented
host expiry timer and no new target reset or error bypass.

**SOURCE_REVIEWED:** in the private NWM image identified in
[native ordering provenance](WEP-NATIVE-ORDER.md), `0x1187d8`–`0x1187f2` reads
the context's stream bitmap at offset `0x25` and bypasses the CREATE builder when
the selected traffic-class bit is set. Otherwise `0x1187f4`–`0x11880e` constructs
the implicit tuple and calls `0x135664`. The pinned Android3DS reference has the
same automatic-create guard in `wmi_implicit_create_pstream`, clears state in
`wmi_pstream_timeout_event_rx`, and retains it in `wmi_disconnect_event_rx`.
No private firmware or disassembly is distributed.

**HOST_TESTED:** actual transport tests, with the recorder enabled and disabled,
cover duplicate suppression across rescan, timeout handling during normal RX and
rescan, malformed/other-class notifications, data-triggered recreation, combined
credit reservation, failed CREATE/data writes, SYNC behavior and full bootstrap
reset. Guarded New 3DS XL visible-to-hidden checks have scoped
**HARDWARE_PASS** coverage: three pre-transition rekeys, two rescans (one
AP_NOT_FOUND), no full radio restart, a complete captured four-way handshake,
byte-verified FTP download, subsequent rekeys and clean shutdown. Full power-off
launches are confirmed for the fixed-image checks. Complete traces directly
confirm one initial CREATE, no stream timeout and no CREATE on reconnect.

A controlled branch comparison retained identical diagnostics, allocator/layout,
dependencies and native 63-byte command encoding. Restoring repeated explicit
CREATE submission and disabling data-triggered recreation reproduced the target
error: duplicate CREATE, completed M2 mailbox write, then target error 23 about
one millisecond later. The wireless capture showed repeated M1 without M2.
The fixed image completed M1–M4 and the verified download without another CREATE
or target fault. Both runs had two rescans including AP_NOT_FOUND, so that scan
alone does not explain the successful fixed run. Both retained their complete
traces and logged clean shutdown.

This supports the lifecycle correction but is only one controlled pair, not an
estimate of failure probability or proof of elimination. Conditioning included
three rekeys in each run, but the control's first update began before FTP readiness
while all three fixed-run updates began afterward. Further comparisons should
account for that startup timing rather than calling these runs fully time matched.

A subsequent one-boot smoke test on the same New 3DS XL/Pi WPA2-AES setup
completed 30 alternating visibility transitions (15 each direction) without packet
recording. All 91 payload downloads matched size and SHA-256, with no download
retries. Pi observations and the full console boot log were retained; the console
log contained no error-level records, target error or diagnostic truncation and
included shutdown. Earlier monitor-limited runs also recovered successfully, but
were stopped because the USB monitor ceased receiving sufficient uplink traffic.
Treat the lifecycle correction as effective for this tested scenario. These
correlated transitions do not establish a general failure probability or coverage
of other hardware/security modes. Keep wireless capture for focused debugging;
routine recovery smoke tests may use verified FTP transfers and Pi/console logs.

## Scanning and parser rules

The channel list comes from firmware and is limited to unique valid 2.4 GHz
frequencies. The profile permits either the declared list length or one extra
16-bit word; the extra word is ignored and never added to the scan. Its meaning
is unknown. Truncated, odd, larger or duplicate lists fail. No host channel list
or regulatory fallback is substituted.

Normal discovery actively probes the configured SSIDs, so hidden networks can
reply with their names. The application supplies either its one explicit INI
SSID or all enabled saved records. Exact SSID bytes are deduplicated before
probing. There is no wildcard probe and no guessed name for a hidden beacon.
Probe responses pass the same SSID, BSSID, channel and security validation as
visible beacons. An AP must reply with the configured SSID to become eligible.

The pinned Android3DS NWM adaptation documents probe slots 0–5 and the 35-byte
command-10 layout. Slot 0 belongs to association; discovery uses slots 1–5, with
a second pass for a sixth distinct saved-record SSID. Three System Settings
slots ordinarily yield three names; WPS-related secondary records account for
the defensive six-record bound. All passes complete before ranking/selecting a
network, so an earlier visible candidate cannot hide a higher-priority one from
a later batch. One failed/incomplete pass fails the entire cycle.

Each pass programs all probe slots, disabling unused entries and association's
old slot 0. Scan parameters enable ACTIVE_SCAN and BSS reporting, retain firmware
active-dwell defaults, set three probes per SSID (native field at offset 14),
and retain 200 ms passive dwell. Only firmware-provided allowed channels are sent;
no transmit-power, calibration or regulatory rules are overridden. Automatic
background/roaming scans remain disabled. Late BSS/completion events are drained
between passes without discarding HTC credit reports. Probe slots are cleared
before successful/absent discovery returns. Any setup/scan/cleanup error requires
the caller's normal terminal quiesce or clean radio restart; partial setup is
never reused. All waits retain cancellation and independent deadlines.

The portable API still permits an empty/null scan plan for passive diagnostics,
with ACTIVE_SCAN clear. Neither active nor passive scanning logs SSIDs. Directed
probe requests necessarily transmit configured names over the air. This behavior
has host protocol coverage. Hidden saved WPA2 startup and short-outage recovery
have scoped New 3DS XL/Pi passes. Visible-to-hidden recovery remains intermittent
with both stream wire lengths; see the controlled comparison above.
A guarded wireless capture and matching console log localize one failure to
`RADIO_TARGET_ERROR` immediately after EAPOL message 2 submission. The console
received message 1 and the supplicant reported no error; the radio reported
`count_status=01` with CPU/error status zero. Authentication/association succeeded
over the air, but no message 2 was captured before AP handshake timeout and
deauthentication. Host submission and the `EAPOL M3 WAIT` stage do not establish
on-air delivery. Capture had no truncation or kernel drops; console teardown was
clean. The target-error trigger is still unknown. See [release coverage](RELEASE.md).
WMI READY uses the profile's 16-byte Nintendo layout. BSS records require the
16-byte header, beacon fixed fields and bounded information elements. Malformed
beacons are discarded before observation. The bounded AP table deduplicates
BSSIDs; configured-profile selection uses security compatibility and signal level.
SSID and key bytes are not diagnostic output. Scanning/association alone do not
establish authenticated traffic; see [security](WPA-SUPPLICANT.md).

## Idle association and missed link loss

The connection sequence retains NWM's `WMI_SET_KEEPALIVE_CMD` (`0x3d`)
with interval zero. A candidate that enabled ten-second idle NULL-frame
keepalive after key submission failed hardware testing: WPA authentication
completed, DHCP requests were submitted, but no IP frames were received.
The candidate was withdrawn. The previous payload then restored DHCP/FTP
operation with the same hidden AP settings, including a verified download.
This implicates the candidate change but does not establish the firmware mechanism.
Calico and the generic AR6k command definition establish the command layout,
not compatibility of a nonzero interval with Nintendo's firmware.

A scoped hidden-to-visible monitor capture reproduced the stale association:
the AP deleted the station, beacons resumed after about 0.94 seconds, and the
console retained its associated/serving state without a disconnect event. Radio
polling continued and START shut down cleanly. Client SYNs reached the AP's
Ethernet/bridge interfaces but no reassociation or FTP recovery followed.

The trace contained no deauthentication/disassociation frames and reported no
kernel drops or packet-cap exhaustion. However, it lacked a known console
transmission during the pre-transition capture, so reception of that side was
not established. This supports a short-restart stale-association explanation,
not proof that the AP sent no notification. Future traces should include a
verified transfer after capture starts to establish bidirectional reception.

A [host-generated idle ARP announcement](NETWORK.md#idle-uplink-announcement)
subsequently passed one hidden-to-visible recovery check: the AP recorded a new
association and DHCP exchange before the client's fresh verified download.
Console diagnostics confirmed disconnect/rescan, no full radio restart and
clean shutdown teardown. Ethernet capture confirmed the periodic announcements. The USB monitor failed
to capture the test AP even during a known transfer, so the triggering wireless
exchange remains unproven; repeatability still needs assessment. For the separate
visible-to-hidden check, see the stream wire-format evidence above. No traffic-idle service
timeout or bypass of target assertions has been added. See [release coverage](RELEASE.md).

## Diagnostic transport recorder

Debug builds enable `FIRMFTP_RADIO_TRACE=1`; release explicitly sets it to zero.
The flag removes both recorder code and the `RadioTransport` trace storage from
release. It does not change protocol behavior, recoverability, or existing normal
error logs. Host radio tests run with both flag values.

The recorder keeps 8,192 fixed 32-byte metadata records (256 KiB) plus a bounded summary in
the existing ARM11-owned FCRAM transport workspace. It observes existing radio
I/O; it introduces no status polls, commands, delays, stream recreation or key
ordering changes. Timer reads for timestamps are local monotonic reads. All work
stays in application context, without allocation or logging on the I/O path.

Records cover control commands before/after mailbox submission, EAPOL/data-SYNC
TX and RX, selected WMI events, scan-drain/reconnect boundaries and session phases.
Beacon/statistics events and ordinary data traffic do not fill the ring. Ordinary
TX and cached/status reads have aggregate counters. Each record includes credit
availability and control/data debt; these show buffer accounting, not target
processing or on-air completion. Sequence numbers wrap modulo 2^32; the eviction
counter saturates. Generations increment on rescan and saturate at 65535.

The first target, malformed-transport or SDIO I/O failure freezes capture before
cleanup can overwrite it. Normal RX timeouts, AP absence, cancellation and credit
backpressure do not freeze it. The retained status sample includes its timestamp,
the four status bytes and pending HTC lookahead header/validity. Cached-lookahead
RX still skips the status read, so detection can lag the actual target fault.
Mailbox summary fields describe the most recent mailbox operation, including the
successfully completed prefix when a later chunk fails. An I/O failure record
identifies the actual failing register address, size, direction and SDIO result.

The reconnect-boundary record survives ring eviction. Its `value` is the observed
stream bitmap: successful host CREATE submissions set a bit and valid four-byte
`0x1007` timeout events clear it. This is diagnostic belief, not firmware
acknowledgment, and never controls traffic or SYNC behavior. Invalid timeout
length/class is counted without changing the existing event policy. The controlled
comparison above supports a stream-lifetime contribution to the hardware failure;
the target firmware assertion itself is not decoded.

`radio trace` DEBUG output appears first in the existing detailed snapshot on a
terminal recorded failure, L+R, or exit. Automatic output respects both sink
thresholds; explicit L+R retains its documented filter override. Output is best
effort and can be truncated if the bounded file queue is already occupied. Debug
uses a 3 MiB file FIFO allocated from the FCRAM heap; a compile-time size check
and host export test cover a complete recorder plus ordinary diagnostic headroom.
Release retains the 64 KiB FIFO and no radio recorder. The expanded capacities
have scoped hardware coverage: complete histories up to 3,329 records reached
the file log without eviction/truncation, with clean shutdown. A frozen
1,021-record failure history remained identical through automatic, L+R and exit
snapshots. Full 8,192-record export is host-tested and reached the SD log in both
manual and exit snapshots during the 30-transition smoke test, without diagnostic
truncation. Each text snapshot was approximately 1.17 MB. Formatting and draining
these snapshots can take several seconds; worst-case shutdown latency remains
unmeasured. Display scrollback remains
independently bounded by its INI setting. A full radio bootstrap
starts a new recorder/time epoch; rescans retain it. No raw packets, SSIDs, MACs,
keys, replay counters, nonces, MICs or target RAM are retained.

Record fields (`v1`):

| Field | Interpretation |
| --- | --- |
| `+... ms`, `gen`, `phase` | Monotonic time since transport initialization, rescan generation, session stage; phase 254 is rescan and 255 bootstrap |
| `id`, `bytes`, `ep`, `result` | WMI command/event and body length, or data category/complete frame length; endpoint; command result. Data category 1 is SYNC, 2 EAPOL |
| `value` for CREATE | Traffic class in low byte, TSID in next byte |
| `value` for key/SYNC | ADD: index/cipher/usage in low three bytes; DELETE: index; SYNC: bitmap |
| `value` for timeout | TX queue, RX queue, direction, traffic class in successive little-endian bytes; event result 1 denotes invalid metadata |
| `value` for disconnect/error | Disconnect status or command ID in low 16 bits, reason or command-error code above it |
| `value` for EAPOL | EAPOL type in low byte, public Key Information flags above it; frame bodies are excluded |
| `value` for phase/drain | Deferred auth RX count for phase (bytes is action depth); discarded old data count for drain |
| `value` for I/O failure | SDIO register address; id is write/read boolean; result is SdioError |
| `credit`, `debt` | Available credits, control debt / aggregate data debt at that record |
| `status`, `pending` | Host/CPU/error/count status bytes packed little-endian; public pending HTC header |
| `last_tx_begin/end` | Sequence of latest recorded control/auth/SYNC start and successful mailbox completion; ordinary data is aggregated separately |

Host tests cover wrap/eviction, immutable first failure, timer wrap, filtering,
secret exclusion, ignored stream-timeout observation, cached-lookahead failure
attribution and partial mailbox failure. A guarded New 3DS XL visible-to-hidden
reconnect reproduced the target error after three completed group rekeys. The
automatic, L+R and exit snapshots contained the same complete retained ring,
confirming freeze preservation on this hardware failure path.

The rescan boundary had all ten credits available, no endpoint debt, an observed
best-effort stream bit still set and no observed stream-timeout events. The new
63-byte CREATE and EAPOL message 2 both completed mailbox submission; the first
fault record followed about one millisecond later, with eight credits available.
The final mailbox transfer completed all 256 padded bytes. A fresh status read
reported the target count-error bit with CPU/error bytes zero and pending control
lookahead. Thus this reproduction was not a credit-wait timeout or a reported
short SDIO write. Wireless capture again showed association and repeated M1 but
no M2, despite verified reception before the transition. The exact moment and
cause of the target fault remain unknown; completed writes do not prove target
processing or transmission.

The pinned Android3DS reference's implicit TX path checks `wmi_fatPipeExists`
before CREATE; its disconnect handler does not clear that bitmap, while stream
timeout handling does. The failing build created the stream unconditionally before initial EAPOL TX on
each connection. The lifecycle correction above now follows the native bitmap
guard. The observed bitmap is host bookkeeping, not proof the target retained
the stream, and duplicate CREATE has not been established as the fault cause.
Frequent unclassified events can evict older history; the reconnect boundary and
immediate failure sequence survived in this check.

## Transfer boundary regressions

Host tests run the production transport with tracing enabled and disabled. Full
profile-sized synthetic blobs verify BMI chunk addresses, content and tail
padding without private firmware. Mailbox tests cross 128-byte padding and
512-byte CMD53 boundaries up to the 1536-byte payload limit, checking RX/TX
contents and cancellation/I/O failure at each chunk. Partial submissions never
increment completed-packet counters or commit transmit credit accounting; the
caller must terminate the failed transport rather than retry a partial packet.

Each HTC function block-size access preserves SDIO cancellation as
`RADIO_CANCELLED`; other access failures remain `RADIO_IO`. A failed setup stops
before any later FBR access or HTC-ready claim. These are protocol/ownership
checks, not physical timing or radio-throughput measurements.
