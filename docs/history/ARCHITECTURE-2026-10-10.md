# Historical snapshot — docs/ARCHITECTURE.md

Archived before documentation consolidation. Statements describe earlier work;
use the [current documentation index](../INDEX.md) for current behavior.

# Native architecture and ownership

M0-001 passed on the operator's 3DS XL / Luma3DS 13.4. M1 adds the isolated
identification layer described in [M1-SDIO](../M1-SDIO.md); after M1-001 failed at CIS
parsing, M1-002 passed once from a confirmed cold launch. Five confirmed M2-001
cold launches now cover the identification repetition target with the same probe.
M2-001 stops at the first HTC message; M2-002 identifies an overly strict target
capacity check. M2-003 separates advertised capacity from bounded host slots and
passes HTC/WMI readiness on one confirmed cold launch. Its channel-list reply
fails before scan; M2-004 adds bounded validation metadata in the existing static
ARM11 workspace. Only the last channel-list event updates that metadata; the
ARM11 application displays/logs it after the existing radio cleanup. No buffer
ownership, concurrency, allocation, interrupt or timeout policy changes.
M2-004 captured a 13-entry reply with one surplus word. M2-005 retains the declared
count as the only channel-list length, allows that bounded surplus in the wire
body, and leaves it out of the scan command. Fixed public error fields and accepted
frequencies extend safe-context logging; execution and buffer ownership stay the same.
CPU ownership, storage, GPIO and command sequences were unchanged by the parser fix.
M2-005 passed one reported cold scan with the known network found on two channels,
both SD checks passing and all HTC credits available at completion. M2-006 adds
four passes of the identical artifact, completing M2's five-launch gate. Two
scans reach the fixed 32-entry AP table and retain both known-network matches;
bounded excess-observation counts are recorded. No ownership or execution
changes accompany evidence capture.
The M0 source/artifact remains preserved in its original bundle. M3-001 adds the
bounded association/EAPOL observer described in [M3-NETWORK](../M3-NETWORK.md),
with no CPU, interrupt, storage-controller, timer or DMA ownership change.

## Native foundation

The startup assembly, link layout, ARM9 storage placement and interrupt controllers
come from the pinned open_agb_firm/libn3ds pair. Source was built unchanged before
M0 adaptations. ARM11 core 0 owns the UI and diagnostic sequence; ARM9 owns FatFs
and the existing SD controller mapping. ARM11 core 1 remains in donor standby;
cores 2/3 are not enabled. No Nintendo OS services or compatibility-mode entry.
`LIBN3DS_LEGACY` is not defined and GBA application sources are not imported.

| Resource | Owner / layout |
| --- | --- |
| ARM9 text, data, BSS | AHB RAM, load/entry 0x08000040; linker enforces end <=0x080F0000 |
| ARM9 stacks | System DTCM 0xFFF00000–0xFFF03C00; IRQ 0xFFF03C00–0xFFF04000; exception upper half of 32 KiB ITCM mirror |
| ARM9 heap | After BSS to donor A9_HEAP_END (0x08100000); one filesystem file and one directory handle |
| ARM11 image | AXIWRAM load 0x1FF89000; vectors precede entry 0x1FF89034; end <=0x1FFEF000 |
| ARM11 stacks | Core 0 0x1FF80000–0x1FF82000; core 1 0x1FF82000–0x1FF84000; main 8 KiB |
| ARM11 MMU tables | Donor setup starts at 0x1FF84000; image follows at 0x1FF89000 |
| ARM11 heap | After BSS to donor 0x20000000; startup/runtime allocation only, bounded diagnostic buffers static |
| Exception stack / vectors | ARM11 exception stack 0x18400000–0x18500000 in VRAM; donor high fallback vectors at 0x1FFFFFA0 |
| Display | GFX owns GPU/LCD interrupt events; VRAM framebuffers; 320x240 bottom console, 53x24 characters, default libn3ds Linux 6x10 bitmap |
| ARM11 clock | Private timer, /256, downcounter auto reload; early clock-switch guard, then reset during __systemInit |
| ARM9 clock | Timer 0 /1024 cascaded into timer 1, stable high/low/high read; timer 3 reserved by donor |
| SD | Same ARM9 TMIO ownership/mapping as base; programmed I/O in M0, no SD DMA |
| Radio identification | ARM11 core 0; physical TMIO2 at 0x10122000; masked IRQs 64/65, one-bit /256 clock, 16-bit PIO, no DMA. Safe stop holds radio reset and disables this clock. |
| IPC | PXI FIFOs, cache maintenance from donor, one outstanding request, <=14 parameter words |

ARM9 startup configures MPU, TCM, caches and exception vectors. ARM11 resets CPU
state, initializes the MMU mappings and VFPv2, and uses the original cache helpers.
CPU compilation stays ARMv5TE/ARM946E-S soft float and ARMv6K/MPCore hard float;
the build checks ELF attributes and instruction-set targets. No New 3DS-only
CPU instruction selection or extra FCRAM is required. Actual ELF/map files are
packaged, rather than assuming code/BSS sizes from the donor application.

## Execution and cross-layer contracts

M0 retains the donor's small kernel for real event/mutex bookkeeping, with one
application context. Hardware event waits poll a live timer with interrupts
enabled and consume events under real kernel locks. This is a diagnostic
execution choice, not a lwIP socket port. After Calico/SDIO review, the selected
network direction is one ARM11 event loop with lwIP raw callbacks (NO_SYS=1),
bounded queues and application-context timers. See M1-SDIO for the donor thread
adaptation requirements. M3-003 links pinned lwIP 2.2.1 for IPv4/DHCP/ARP/ACD/
ICMP; M3-006 enables bounded raw TCP, while FTP remains disabled. lwIP dual stack is the later IPv6 path, retaining
Ethernet frames below IP and address-family-aware interfaces above it.

PXI's ARM9 ISR only captures one bounded FIFO request, sets pending state and
returns. ARM9 main executes the filesystem operation with IRQs enabled and sends
the response. The ARM11 caller retains all buffers until completion. Input/output
buffers have cache maintenance at the donor boundaries; separate 32-byte-aligned
outputs avoid dirty neighbors during invalidation. ISR/main handoff uses compiler
fences on that one CPU; these are not a replacement for inter-CPU cache operations.
An incomplete IRQ packet or second pending request latches a protocol fault.

The filesystem owner is ARM9. ARM11 uses synchronous operations on only fixed
project paths. M2 firmware reads are bounded to 42475 bytes into a 44000-byte, 32-byte-aligned static pool; other reads are <=513 bytes, config <=512 bytes, and M2 logs <=12288 bytes. FAT
metadata accesses can take longer than payload reads; a 5-second PXI deadline
stops the application if the peer fails to complete. It does not promise prompt
cancellation of an in-flight card write. No retry is issued after that failure.
The log completion helper tracks filesystem-written bytes independently of sync
and close and returns the first error; host adapters are never linked to target.

## Safety and failure semantics

M0 hardware waits use independent counters, not a timeout checked only after the
missing IRQ. Clock startup checks for counter movement. DMA setup, I2C busy,
MCU events, GFX events, PXI, TMIO responses/data/FIFO and sleep completion have
explicit deadlines. No hardware retry is added; donor I2C address retries stay
bounded at eight and SD enumeration at 200. TMIO expiry is a terminal stop;
ARM11's independent PXI timeout then retains the last filesystem stage. Ordinary
FatFs errors return to a responsive diagnostic screen. Standby/main idle and
terminal panic loops are intentional, not hardware waits.

SD mount is moved after the first visible checkpoint. M0 omits codec/HWCAL file
loading and uses only digital buttons, avoiding unnecessary audio/ADC setup.
Display initialization retains the donor default backlight calibration; this is
not radio calibration and does not read NAND. M2 adds the separately validated
radio profile described in M2-RADIO.md; its native helper reads real radio EEPROM
calibration. No host-generated calibration or regulatory override is used.

Historical M0 configuration was a deliberately small shared diagnostic schema, not a partial Wi-Fi/FTP
config. Only the exact root `sd:/ftp/` was allowed (native filesystem spelling
`sdmc:/ftp`); root existence/type is checked. Unknown, duplicate, overlong, NUL or
control-containing input fails without echoing it. No client can reach any file.

In M1, the shared diagnostic schema is read from `sdmc:/3ds/firmftp/m1.ini`.
Only `allow_log_write=1` plus a new local A press after successful before/after SD
checks permits a new `sdmc:/3ds/firmftp/m1-<source-id>-<0..9>.log`, including after
a safe radio error. FAT CREATE_NEW rejects existing names
including aliases/case-equivalent names. No directories are created by the payload,
no files are deleted, and failed logs remain for inspection. Sync/close success
is required for LOG CLOSED; rename/power-loss atomicity is not claimed. Default
reads do not create logs or update boot files.

START explicitly unmounts and uses the donor's MCU power-off register operation,
checks its acknowledgment and has a 2-second power-off deadline. At the operator's
request, M3-011 restores ARM11 fatal-path ARM9 cleanup and A/B/X/Y power-off.
The raw PREPARE_POWER request has a100ms FIFO-send and5s reply deadline; an
in-flight command's response is consumed before matching the cleanup response.
ARM9 queues this request separately from its ordinary one-command mailbox and
executes fsDeinit (close files, unmount drives) from the application loop after
any current operation finishes, never re-entering FatFs in its PXI ISR.
An acknowledgement means fsDeinit returned; its inherited per-file close/unmount
errors are not reported individually. If ARM9 has faulted or fails to respond,
the screen labels that limitation and still permits local shutdown.

Build ID and last stage remain at the top of the bottom display. Register dumps
and up to72 stack words fit above the cleanup result, sensitive-data warning and
keypress instruction. ARM11 stack reads are restricted to the known core0/1
stack bounds, not arbitrary AXI RAM; the ARM9 packet retains its96-word bound,
and undisplayed words are drained. A partial ARM9 packet is marked incomplete.
Release the face buttons, then press A/B/X/Y: an already-held button cannot
dismiss the crash. Failure to power off within2s is displayed without an IRQ wait.
These intentional input/terminal waits do not perform SD logging. Low-level
m0_fault FAIL STOP and early pre-display failure limitations remain separate.

Raw stack/register dumps can contain passphrases, PMKs or other key material.
Per the user's explicit preference, crypto work buffers and upstream libraries
retain their original storage. Do not treat a raw crash photo as a sanitized
log or attach it to a public report. The ordinary A-saved project log remains
sanitized and is never invoked from an interrupt or panic handler.


## M2 application sequence

M2 keeps the single ARM11 application owner. After config/root/fixture checks,
it reads four exact-sized firmware files through ARM9 into the static pool.
The identified M1 session is borrowed through a synchronous continuation before
its existing cleanup. M2 validates SHA-256 and Atheros compressed output bounds,
then performs BMI bootstrap, HTC services, WMI readiness and one passive scan.
M2-RADIO.md documents every target write, owner, buffer limit and deadline.

The workspace has two 2048-byte packet buffers, eight endpoint records, up to
32 channels and 32 AP records, a 64-entry stage trace and 12288-byte RAM log.
No post-startup heap growth or host adapter enters this path. FIFO transfers
remain 16-bit PIO on the original one-bit SDIO clock; frame transfers split at
512 bytes, with no DMA/cache ownership change. Uploaded bytes are counted at
successful SDIO submission, separately from protocol readiness and scan result.
No TCP-acknowledged or filesystem-transfer counters are invented before M3/M4.

Config is `sdmc:/3ds/firmftp/m2.ini`, schema m2-v1. It accepts only the fixed
export root/profile, log opt-in and an optional 0..32-byte hexadecimal SSID.
`prepare_sd.py --prompt-ssid` writes that private value only to the SD. It is
never printed, bundled or logged. Missing config/root still fails closed.
M2 requires a matching AP to report M2 READY. NO_NETWORKS, SCAN_TIMEOUT,
SCAN_FAILED, AP_NOT_FOUND and AP_UNCONFIGURED are separate results.

The same local A/log and START/shutdown rules apply, now with separate
`m2-<source-id>-<0..9>.log` files and the bounded larger log. M1 cleanup runs after
every returned M2 result. The radio is held in reset while SD is rechecked and
while the result screen is idle. No network thread, live link or FTP listener
remains active after the experiment. Photos can identify the last M2 stage;
RAM evidence survives only until normal power-off, unless explicitly saved.


## M3 application ownership and private state

The single ARM11 core-0 event loop and ARM9 filesystem owner remain unchanged.
M3-003 introduced lwIP raw callbacks/NO_SYS=1, without a new scheduler.
Association/M1 and M2 TX/M3 MIC passed on the documented console. M3-003 validated
key data and submitted M4/keys, then stopped on frame format before DHCP readiness.
M3-004 reached CHECKING then stopped on unsupported SNAP framing. M3-005
passed DHCP after bounded unsupported-LLC/OUI discard. M3-006 continues the live
lease into one finite memory-backed TCP diagnostic before close/reset/SD recheck.
See M3-NETWORK.md for exact command profiles, deadlines and evidence limits.

Before radio startup, explicit `wifi_auth=passphrase` reads only m3-psk.txt
into a fixed aligned buffer and derives the PMK. Missing wifi_auth or auth_file
selects the original 1148-byte digest/SSID-bound input (PMK or passphrase selector).
All native modes now obtain a fresh device SNonce; no reservation or marker writes.
The legacy reservation routines remain host-tested for old-format compatibility,
but are not called by the native loader. One filesystem owner, no IRQ file I/O.
Inputs and selected material are zeroized on completion/error.

The fixed auth context retains a public result plus PMK32/SNonce32/ANonce32/
PTK48/replay8/reply[121], GTK16/RSC8, prior M3[512] and AP RSN[257]/RSNXE[18].
PMK is erased after PTK derivation. M3 verification
uses at most a 512-byte temporary frame plus SHA/HMAC state; the TX body is 145
bytes (M4 123). Auth does not allocate. Borrowed frames live only
until the next receive; authentication copies bounded fields synchronously.
MbedTLS portable SHA-1/AES uses the local volatile zeroize hook. AES-wrap output
is bounded/cleared. Each key command is submitted once; duplicate M3 only resends
M4. All private auth state is cleared on return/error and radio reset follows. Public diagnostic fields contain only counts, sizes,
flags and errors. RX/TX buffers are cleared after the borrowed radio session.

The M3-014 entropy path replaces SD reservation durability with fresh native
sampling on each attempt. Existing marker files are preserved for old-payload
rollback. No secrets are accessible through the network interface.


## lwIP resources and shutdown (passing M3-007 traffic path)

One static IPv4 netif and DHCP client live in ARM11 BSS, with a private 32 KiB
lwIP heap, eight 1536-byte RX pool slots, eight pbuf headers, two UDP PCB slots,
eight timeouts, eight ARP entries and four 1506-byte TX slots. Heap/pools have
explicit eight-byte alignment. No libc allocator or second execution context is
used. TCP has three PCB slots, one listener,32 segments; MSS1024, receive
window4096, send buffer8192, send queue32, out-of-order queue disabled. MTU1492
keeps SNAP overhead inside the supported 802.3 length1500. IPv6, fragmentation/reassembly, forwarding, DNS, IGMP and socket/netconn are off.
The 8 KiB core-0 stack and linker region bounds remain unchanged; the actual
ELF/map and instruction attributes are verified per build.

RX conversion copies Ethernet II to a bounded pbuf and passes ownership to
ethernet_input; failed input is freed by the caller. Raw output callbacks copy
chains to the fixed four-frame queue and return ERR_MEM when full. They do not
call radio/SD/UI. Application context borrows a queue head until SDIO submission
succeeds; RX callbacks during credit waits can append but cannot remove it.
Queued, submitted and discarded bytes/frames are distinct counters. No air/TCP
acknowledgment is inferred. Link loss/cancel/timeout clears queued packets and
invalidates IP before returning to radio cleanup. IP readiness requires a usable
unicast DHCP lease and live netif; there is no static/AutoIP fallback.

The fixed NWM2/802.3 frame validator is shared between EAPOL and IP.
Lengths are exact except for zero padding to the minimum Ethernet60 extent
(NWM body62); only declared data reaches higher layers. Other surplus/padding,
bad headers are rejected with a named check. M3-005 requires common LLC3 and
recognized SNAP8; unsupported LLC/SNAP OUIs are counted and discarded after
length/extent/padding checks, with no auth/IP call, reply, allocation or deadline
reset. Last ignored-frame predicates are retained across accepted packets.
Diagnostics retain counts,
type and validity predicates, never packet/address bytes. Buffer ownership and
maximum sizes are unchanged; see M3-NETWORK.md for the source-backed hypothesis.

sys_now uses the caller's independently timed milliseconds; application polling
services sys_check_timeouts. DHCP XID/ACD timing uses a noncryptographic expansion
of device-generated per-attempt nonce bits, never WPA randomness or TCP ISNs. At stop,
linkoutput is disabled before TCP and DHCP/ACD shutdown, then administrative down cleans
ARP (including any pending release), the netif is removed and addresses/queues
are cleared. Host tests detected and fixed a retained ARP buffer caused by the
reverse shutdown order. Final packet/UDP/TCP/heap use must be zero; bounded cyclic timers
remain (TCP adds a lazily scheduled timer until all PCBs are gone). No DHCP release delivery is promised. A restarted port resumes cyclic
timers at the new start epoch; the native probe performs one attempt per boot.

Public diagnostics retain lease-obtained/counters/high-water use, never IP/packet
bytes or keys. Only the local screen displays the live IP/port, and the last lease marked closed.
M3-004 also retains the DHCP state immediately before stop and the sampled-state
bitmask; the final OFF state alone cannot diagnose how far negotiation progressed.
Credential reads and device entropy collection finish before networking; the optional log is written only
after network close/radio cleanup and both SD checks. Storage ownership, cache
maintenance, IRQ paths and startup are unchanged.

M3-BUILD-003 debug ARM11 BSS ends at 0x1ffd227c (release0x1ffcf0dc), below
0x1ffef000. Debug disassembly shows the two largest added fixed frames:
flush_ip1552 bytes and m3_decode_data1576 bytes; their nested security/lwIP paths
were inspected against the unchanged8KiB stack. This is source/disassembly
review, not a measured hardware stack high-water or formal whole-program proof.

M3-BUILD-004 BSS ends at 0x1ffd32a4 debug / 0x1ffcf0fc release, below
0x1ffef000. Debug fixed frames remain flush_ip1552 / m3_decode_data1576; new
framing checker uses40 and conversion48 bytes. This disassembly check does not
replace a measured hardware stack high-water.

M3-BUILD-005 BSS ends at 0x1ffd32a4 debug / 0x1ffcf11c release, below
0x1ffef000. Debug fixed frames: flush_ip1552 / m3_decode_data1576, validator16,
converter48 bytes. One retained public ignored-frame descriptor and two counters
add bounded state; no new queue/allocation. Hardware stack high-water unmeasured.


## M3-006 TCP and stream ownership

The raw callback owner uses no sockets, worker or fake locks. Receive retains
one lwIP pbuf chain; a second callback returns ERR_MEM without taking ownership.
The application pump copies at most256 bytes per step into a fixed4096-byte
stream block, then calls tcp_recved only for consumed bytes. Unconsumed data
retains receive-window pressure. Sixteen steps bound one pump. Output borrows a
codec segment only until tcp_write(COPY) accepts at most1024 bytes. The codec
then reuses its buffer safely; TCP retains its own bounded heap copy. A full send
queue leaves the codec output pending. Callbacks do not invoke radio/filesystem
operations or unrestricted logging; the event loop continues timers and UI.

Received/consumed bytes include protocol headers; queued/ACKed bytes include the
greeting, response headers and deterministic data. Stream bytes count only
validated payload, separately in both directions. Final success requires the
aggregate hash/byte count, >=600000ms on the independent console timer, all
queued bytes TCP-ACKed, peer FIN and completion of LAST_ACK. A second connection
is aborted predictably. Unsupported pairwise rekey, disconnect, address change, protocol,
idle and transport failures close the test. This is not a persistent service.

After tcp_close succeeds the PCB is no longer dereferenced. The pinned lwIP
active list tracks pending closure by this port. Shutdown removes the listener
and aborts project-port PCBs in active/TIME_WAIT/bound lists, including half-open
SYNs and closing PCBs, with callbacks detached. Application-owned pending pbufs
are freed separately; lwIP frees its refused data. Linkoutput is disabled before
this teardown so no old queued traffic survives. Diagnostics retain only public
result counters/hash. The stream workspace and private ISN key are cleared.

TCP ISN uses RFC6528's clock plus keyed connection tuple through the upstream
LWIP_HOOK_TCP_ISN interface. Per-boot key20 = HMAC-SHA1(PMK32, ASCII
`firmftp tcp isn v1` || reserved OS-random SNonce32). Tuple is IPv4 source4,
destination4, local port2, remote port2 in network byte order; first32 big-endian
HMAC bits plus sys_now()*250 form ISN. The PMK remains secret although SNonce is
public on air. This does not authenticate diagnostic clients or protect against
on-path/PSK-holding peers; the scope is a trusted LAN. No clock-only/public seed
protects TCP sequences. HMAC failures prevent service. No private format change
or additional credential prompt is needed. All imported crypto remains pinned.

M1 identification stays8s, bootstrap continuation60s and individual command250ms.
Only after M2 scan success, a one-shot callback starts a service epoch <=900000ms.
M2's bootstrap remains45s and accepts the same explicit transition once; neither
callback can renew an expired deadline. M3 association/EAPOL/DHCP/credit waits
retain their own limits. The TCP service waits120s for its client,30s without
consumed/ACKed progress,5s for closing, and <=15min overall. Unknown traffic
cannot extend those absolute epochs. Current32-bit ticks remain wrap-safe under
the checked ticks/ms bound. Credit-return totals are32-bit for the longer run.

## M3-007 group-key transaction ownership

The same ARM11 event loop owns the group handshake. Auth retains KCK16/KEK16
until disconnect; PMK and pairwise TK still clear at the existing milestones.
New fixed private state is GTK fingerprints[16][20], four slot bindings,
pending/current fingerprints[20], previous group frame[512] and its length.
No heap or new packet queue. Plaintext GTK/RSC are retained only until successful
key submission, then cleared. All private context is zeroed on every return.
Public result holds counters/lengths/indices/timing only, never fingerprints.

The auth layer validates/copies a borrowed G1 synchronously and owns the pending
key plus G2. The preflight layer is the sole submitter: SYNC, KEY, SYNC, G2.
It marks key submission only after the transport accepts the command; this
does not independently prove radio execution. Duplicates cannot replace pending
key/index/RSC, and cannot emit another key command after commit. Same-counter
requests must match the prior authenticated frame exactly. A16-key history with
slot bindings prevents reinstallation even after a newer GTK has displaced one.
Bounds stop at15 new GTKs or64 group requests; no eviction silently removes
protection. See M3-NETWORK.md for wire format and source provenance.

The GROUP KEY UPDATE checkpoint temporarily overlays DHCP/TCP and restores its
previous stage without changing earlier timing evidence. A6s total deadline
and1s per-credit wait bound the transaction; cancellation remains serviced.
lwIP input and timers, TCP callbacks and UI continue in credit polls. Outgoing
IP remains bounded by the existing four slots while key commands are ordered.
One IP submission already waiting for credits may finish before the next group
transaction starts; subsequent queued packets are deferred. No simultaneous
owners, ISR crypto, locks, filesystem writes or deferred hardware buffers.
Error cleanup remains TCP/IP invalidation, secret erasure and radio reset.

M3-BUILD-007 ARM11 BSS ends0x1ffe0cec debug /0x1ffdbb44 release, below0x1ffef000.
Actual debug frames including saved registers: group receive656, KDE456,
AES unwrap264, HMAC216, update_group72, service_auth24; decode1576 and flush1560.
Nesting was reviewed against the unchanged8192-byte core0 stack; hardware stack
high-water remains unmeasured. ARM9 binary remains byte-identical to M3-005/006.

## M3-008 negative authentication ownership

M3-007 is the preserved working traffic image; the current native entry point
selects a dedicated bad-PMK probe. After ordinary marker reservation, a32-byte
stack copy of PMK is changed, handed to the unchanged fixed auth context and
zeroized. The caller's private material is cleared at the existing boundary;
the SD auth file is never modified. Both normal and negative portable paths
remain host tested. No new heap, queue, IRQ owner or storage operation.

The probe exposes one mode flag and one substitution boolean; it refuses mixed
negative/IP options and stops on an unexpected valid MIC before M4/key/IP.
The normal short auth/credit/cancel deadlines remain; there is no long-service
timer extension or TCP ISN seed/listener in this artifact. A result classifier
preserves the real radio/auth failure and requires an associated AP/submitted
M2 with no completed auth. Missing AP/cancel/transport failure cannot be passed
off as bad-credential evidence. Final screen additionally requires SD/reset
checks and no IP/TCP startup. Shutdown and secret erasure are unchanged.

M3-BUILD-008 BSS ends0x1ffe0cdc debug /0x1ffdbb74 release, below0x1ffef000.
The new initializer uses a64-byte fixed debug frame including saved registers;
classification is a leaf without a stack frame. The8192-byte core0 stack and
ARM9 binary are unchanged. No measured hardware stack high-water claim.


## M3-009 disconnect decoding and diagnostics

Application-context event decoding now accepts the pinned full disconnect's
optional one-byte array placeholder, without consuming its tail or changing
compact layouts. Three public length/layout fields are captured before validation;
reason/status are reset and only filled after a valid extent. Authentication
classification and teardown are unchanged. Malformed events remain fatal.

Debug decoder frame is 16 bytes including saved registers, down from 24;
write_log is 360 bytes, up from 352, with append_log unchanged at 32. The fixed
12,288-byte RAM log, 8,192-byte core0 stack, queue bounds and interrupt/storage
owners are unchanged. No allocation or private-byte logging is added. BSS ends
0x1ffe0cfc debug / 0x1ffdbb74 release, below 0x1ffef000; ARM9 remains identical
to the passing M3-007 image. Hardware stack high-water is still unmeasured.

## M3-010 passive absence diagnostic

One additional fixed M2Config holds a non-secret synthetic scan target. The
existing preflight workspace observes the original configured AP only as a
positive RX witness; it never enters `m3_preflight` in this image. No auth file
read, nonce marker, auth initialization, TCP seed or long-service transition is
performed. Even an unexpected target match returns directly to radio cleanup.
The normal/bad-key portable paths remain in source and host coverage; their
issued working native bundles remain unchanged.

The helper borrows the input config synchronously and writes only a distinct
output object; null/invalid/aliased inputs fail without mutating the original.
The caller owns both configs until the scan returns. The scan observer receives
validated borrowed WMI bodies and cannot call the transport. Absence checking
uses only public result fields; zero matches alone is insufficient without
scan completion, a configured compatible AP witness and AP_NOT_FOUND.

Private radio RX/TX, captured BSS identities, observer identities/IE buffers and
temporary target config are erased after every radio continuation, including
scan errors. Public scan counts and the original SD logging opt-in survive.
All waits/IRQ/storage owners and bounds remain those of the verified passive
scan; no scheduler, heap or network/file interface is added.

M3-BUILD-010 debug BSS ends0x1ffbdfd4 / release0x1ffba48c, below0x1ffef000.
Final debug disassembly has fixed16-byte absent-config frame, leaf classifier,
48-byte radio continuation and unchanged360-byte write_log; core0 stack8192
and RAM log12288 remain. Credential read/reservation, auth init, preflight
association, TCP seed, data TX and long-service entrypoints are absent from
this native ELF. This source/binary review supports the scan-only constraint,
not a physical test result. Hardware stack high-water remains unmeasured.


## M3-014 entropy ownership and lifetime

One ARM11 application caller collects 64 alternating 32-bit PRNG reads through
existing ARM9 IPC_CMD9_PRNG_GET_RAND0/RAND1. ARM9 main-loop dispatch reads
0x10011000 and 0x10011010; short IRQ handlers only queue requests. Neither the
constant 0x10011020 seed register nor OTP is accessed. A dedicated static aligned
32-byte receive line avoids unrelated stack/cache sharing. Existing PXI flush /
invalidate ownership applies; ARM11 clears and cleans the receive line after
copying each word. No new IPC command or libn3ds change is needed.

Portable m3_entropy_nonce owns raw256, two preceding lane values, seed32 and
an initialized MbedTLS CTR_DRBG context on stack. Reject equal consecutive
values on either lane (gross stuck-source check only), hash the samples with
SHA-256, seed AES-128 CTR_DRBG with 32 bytes and explicit zero extra nonce length,
personalization `firmftp 3ds snonce v1`, and generate SNonce32 once. The seed
callback permits exactly one 32-byte request. Raw/hash/state are erased; no heap,
retained PRNG state, raw-value logging or host/time fallback. Output remains
owned by authentication/TCP seed setup and is cleared by existing lifecycle code.
Device entropy also feeds the existing keyed TCP ISN and DHCP/ACD seed path.

The collector checks cancellation and an independent 2-second deadline between
reads and after generation. Existing PXI has 100ms send / 5s response deadlines;
in-flight calls cannot be preempted and peer failure enters diagnosed terminal
FAIL STOP. Thus outer 2s is not a hard preemption bound: one bounded IPC call
may extend it. Ordinary IO/stuck/deadline/cancel failures clear output and stop
before radio commands. PBKDF2 retains its independent 30s deadline. Fatal stack
and registers remain sensitive; raw entropy must never enter normal logs.

GBATEK documents changing per-read values used to seed generators; it does not
quantify entropy per sample or promise independence between lanes. Hashing/DRBG
cannot create entropy. This source choice is SOURCE_REVIEWED, collector/crypto
HOST_TESTED, and physical cold-start behavior HARDWARE_PENDING under M3-014.


M3-014 hardware update (2026-10-09): **HARDWARE_PASS**, one reported cold launch
using device entropy/passphrase mode, WPA2/DHCP/three pings, one GTK renewal and
clean local shutdown. 64 samples collected in 1.115 ms, no host nonce reserved.
See [result](../../tests/hardware/M3-014.result.json). This supersedes the earlier
HARDWARE_PENDING status for this path, without establishing an entropy rate,
lane independence or a cross-boot statistical claim. M3 is covered across
recorded revisions; M4 FTP and later reconnect/active-transfer recovery remain.

## M4 concurrent FTP and asynchronous SD ownership

The user expanded single-session MVP scope to configurable concurrent sessions.
The chosen model remains NO_SYS=1/raw callbacks on one ARM11 core. ARM9 alone
executes filesystem jobs; PXI begin/poll permits networking/UI progress during
SD reads. Exactly one transaction may own cache-aligned shared buffers; callers
retain them through response and cache acquisition. New jobs rotate among bounded
slots. Stop closes sockets, drains pending storage and closes handles before SD
rechecks/logging. No filesystem/FTP work is dispatched from an IRQ.

See [M4-FTP](../M4-FTP.md) for interfaces, limits, cache rules, NOLOAD FCRAM map and
test limitations. Existing exception diagnostics and ARM9 unmount/key shutdown
are retained. Native handle membership now uses bitmap ownership, necessary
when lower-numbered handles close while higher-numbered sessions remain active.

## Upstream supplicant replacement (M4-002)

The pinned upstream RSN/WPA state machine now owns handshake/replay/MIC/key-data
and GTK negotiation. Native adapters provide bounded OS/timer/crypto/RNG services
and copied FIFO key/TX operations; DHCP is gated on completed hardware submissions,
not merely upstream's state transition. See [port contract](../WPA-SUPPLICANT.md).
The private 128 KiB arena uses the existing initialized FCRAM work region; no new
CPU, IRQ, storage owner or scheduler. Logs report actual adapter counters and
allocation high-water, with upstream key/hexdump output disabled. Incoming IP
uses the started/not-stopped interface lifetime, including FTP SERVING, rather
than the previous stage enum upper bound. This fixes an untested M4 regression.

## M4-003 MTU and event-loop budget

IPv4 MTU1500, DIX frame1514 and native NWM/SNAP envelope1524; four TX slots grow
by8 bytes each, and native RX/TX scratch bounds follow the same constants.
PBUF_POOL_BUFSIZE1536 is sufficient. TCP MSS1024 and send/receive limits stay
unchanged. FTP idle radio polling is bounded to1ms per call rather than20ms;
other stages keep20ms. A copied chunk can immediately start one asynchronous
read, preserving ownership and storage serialization. New public timing counters
support hardware performance analysis. See M3-NETWORK and M4-FTP for evidence.

M4-004 adds a one-shot M1Link data_clock callback called by the native owner only
after successful M2 profile/bootstrap/scan validation. It synchronously switches
the exclusive radio controller to CIS-bounded /16, retaining one-bit PIO. The
same command deadline/UI cancellation and session cleanup apply; the SD controller
is untouched. See M1-SDIO.md for the exact transition, guards and provenance.

M4-005 follows the verified 4.19 MHz transition with one-shot four-bit selection.
The ARM11 M1 owner changes card CCCR via CMD52, then the isolated radio controller
width; no data transfer crosses that intermediate mismatch. Readback and existing
command/cancellation deadlines apply. Partial failure is terminal with radio reset;
no attempt is made to continue at a guessed width. ARM9 SD ownership is unchanged.


## M5 upload ownership and authorization

See [M5-UPLOADS](../M5-UPLOADS.md) for state/error contracts. Fixed per-client upload
chunks and a retained raw-lwIP pbuf use the existing `.m4_work` arena; the section
name and 2 MiB limit are retained. ARM9 is the only filesystem executor. Upload
jobs use existing FOPEN/FWRITE/FSYNC/FCLOSE/FRENAME/FUNLINK IPC with aligned path,
count and data buffers and existing cache/deadline semantics. No new IPC opcode,
thread, IRQ owner, NAND path or donor-library patch is introduced.

The public configuration gains optional allow_writes (default false); a separate
runtime unlocked flag is set only by a fresh X key edge while serving and reset
by configuration parsing each boot. STOR checks both at command acceptance.
Final names are never opened for write. Reserved 8.3 temporary files are owned
only after successful FA_CREATE_NEW. Receive credit follows successful full
chunk writes; 226 follows sync, close, no-replace publication and data close.
Cancellation drains pending jobs before owned cleanup. Dispatched publication
cannot be undone; ambiguous commit failures retain both names for offline review.


## M5-002 unified configuration lifetime

The one configuration read is firmftp.ini, at most 1536 bytes, into the existing
aligned ARM11 I/O buffer (expanded to that bound). The portable parser reuses
Wi-Fi and FTP validators; it splits fields into bounded temporary buffers that
are erased on every return. A FirmftpConfig owns initial settings and either a
passphrase or a PMK. After ARM11 copies Wi-Fi/FTP settings to their owners, the
credential wrapper borrows the key once, using existing derivation and device
entropy. Initial key and duplicate FTP buffers are cleared before radio startup;
all remaining initial config is cleared on diagnostic exit, including failures.
The native loader no longer opens m3.ini, m4.ini, m3-auth.bin or m3-psk.txt.
Compatibility parsers and auth-file APIs remain only for migration/host regression
coverage. Network/FTP/storage state machines are unchanged from M5-001.

## M6 receive/recovery changes

See [M6-RELIABILITY](../M6-RELIABILITY.md) for fixed per-session upload rings,
storage-credit ownership, bounded scan/reassociation recovery and fresh entropy. The
FTP arena is now named .ftp_work with identical 0x20000000 base and 2 MiB limit;
its symbols/files use Ftp/ftp_ names. Historical sections above retain their
milestone vocabulary. M6-004 moves the 32 KiB log and 18 attempt summaries into
the existing .ftp_work FCRAM arena; the latest 64 trace stages remain in CPU RAM.
First-boot workspace initialization precedes attempt recording, and log formatting
writes every exported byte even on early failures. Later reloads preserve both.
No CPU, SD controller, interrupt, IPC or radio transport ownership changes.


## Recovery workspace lifetime correction (M6-003)

The .ftp_work region is NOLOAD and cleared exactly once per payload boot before
its first use. It contains storage buffers, WPA allocator blocks, and lwIP heap/
pools. Allocation initialization flags and lwIP timer pointers have process
lifetime outside this region; a drained network session does not relinquish
allocator metadata or cyclic timers. Reconnect must preserve those contents.
ftp_native_load resets only its own drained storage array and callback setup,
refuses a pending ARM9 owner, reloads configuration and relocks writes. Per-layer
start/stop owns session/secret reset. It must never blanket-zero the shared arena
after its allocators have initialized. The actual native reload is exercised by
a host SD/PXI/cache shim, with first-boot clear, three preserved-memory reloads,
relock, cancellation and in-flight ownership checks.

M6-003 recovery used bounded full radio bootstrap. Ordinary link loss
can instead keep a healthy HTC/WMI transport, invalidate keys/IP/FTP sessions,
then scan/reassociate. Implementing that requires an explicit resumable radio
session lifetime and a separate hardware gate; full reset remains a fallback
for transport faults. Neither the allocator fix nor cold-bootstrap evidence
proves that future state transition.


## Live-radio recovery candidate (M6-004)

Ordinary loss releases FTP/IP/supplicant owners, waits 1/2/5 seconds (capped at 5),
then reloads config/root and fresh entropy. m2_rescan sends WMI disconnect and
key-index deletes 0–3 before selecting an AP, restores only the firmware's known
allowed-channel list, drains queued traffic, and repeats passive scanning. Old
data endpoints are discarded during this transition, while HTC credit reports
are still decoded; malformed framing remains fatal. No old frame reaches a new
IP/auth instance. Queued old scan events outside the new scan window are ignored.
The same verified device identity is retained because READY is not re-emitted;
AP selection, RSN validation, association, supplicant, DHCP and FTP restart fresh.
No firmware upload, radio power/reset or SDIO re-enumeration occurs on this path.

A boot-lifetime budget allows 16 rescans and one full-rebootstrap fallback for
transport/scan timeouts only. An independent pump deadline limits each outage to
180 seconds from recovery scheduling; cleanup drains existing bounded ARM9 work
before returning. Success clears the outage timer, never the boot budget. Initial
failure and security/protocol/storage errors stop. B/START cancel all waits.
The live M1/M2 service deadline is not renewed by soft retries; it remains one
hour from the radio's original service handoff. Full fallback uses the established
M1 quiesce/bootstrap path. Neither this path nor shortened waits have hardware
evidence yet; M6-003 is the last verified AP-recovery implementation.

Attempt records use kind 0=initial, 1=rescan, 2=full restart; started/ended/ready
are timer ticks, wait_ms is the preceding scheduled wait actually observed.
A zero ready means FTP was not reached. elapsed_ms includes service time; use
ready-started for join latency. Allocation high-water marks are boot-lifetime;
FTP transfer counts, ring high-water and filesystem latency belong only to that
attempt. Failed pre-service attempts have zero FTP snapshots. Each clean flag
checks released software owners; the final attempt also checks M1 quiescence.
The final standalone FTP summary describes the last service, if any.

M6-004 verified debug arena usage: 1073472 of 2097152 bytes. CPU image
ends at 0x1ffe72bc below 0x1ffef000; stack reservations are unchanged.


M6-004 / HARDWARE_PASS: the live-radio path recovered with eight rescans and no
full restart. All client checks, direct SD hashes, write relock, old-session
rejection and post-recovery integrity passed; all attempt owners cleaned up.
See tests/hardware/M6-004.result.json. Timeout fallback/exhaustion remain untested
on hardware; this run does not complete the ten-launch/30-minute M6 gate.


## Chronological logging (M6-LOG-001)

See [LOGGING](../LOGGING.md) for record, viewer, file, ownership and failure semantics.
This supersedes the A-generated 32 KiB snapshot and 64-stage trace ring. One
ARM11 event loop emits/filters variable-length byte-ring entries, draws the top console and schedules
optional asynchronous ARM9 writes. No ISR logging, new thread or hardware change.
Workspace zeroing now has an explicit boot initialization entry point before
logger use; FTP reconnect reuses it without clearing live logger/allocator state.
The native FAT file table adds one slot with a widened bitmap for 32 FTP files
plus the persistent event file; directory capacity remains 32.


M6-LOG-002 separates one boot-allocated FCRAM display ring from a fixed 64 KiB
file FIFO. Stream formatting feeds both; only display copies can be truncated by
scrollback capacity. The FIFO uses synchronous bounded backpressure only when
full. `ftp_native_storage_yield` latches a completed PXI result and preserves its
FTP owner/buffer until normal poll, allowing log batches without stealing replies.
No event callbacks run recursively during a producer's drain. Ordinary scheduling
remains asynchronous and ERROR requests ordered immediate write/sync. See LOGGING
for byte/header bounds, allocation ownership and exact row-navigation semantics.


M6-LOG-003 removes periodic/attempt diagnostic emission. Exit snapshots obey the
configured severity (INFO transfer totals, DEBUG detail); manual START requests can
bypass it using a retained record flag, without altering the normal threshold.
Snapshot file writes use nonblocking best-effort admission with a reserved tail
marker; they never call the queue backpressure drain. A portable edge/cooldown
gate prevents held-button repeat and accepts at most one request per five seconds.
Normal ERROR sync and byte-ring scrolling remain unchanged.

HOME uses the MCU HOME_PRESS event in the existing main-loop pump to request the
same graceful cancellation, log drain/sync/close, SD unmount and power-off path.
START invokes the debounced explicit diagnostic snapshot; B still stops service.
HOME is not a PAD bit: its extra-key bit overlaps SELECT in the PAD namespace.
Only HOME press/release MCU events are consumed; unrelated cached events remain
owned by their existing callers. Shutdown takes priority over simultaneous START.

The UI input adapter receives both held PAD state and press edges. Vertical log
scroll repeats after 400 ms, then every 75 ms with one row maximum per pump.
Redraw-only calls during file drain do not reset held-key state. Left/Right
remain edge-triggered; opposing vertical keys cancel repeat.

M6-LOG-004: ring header metadata and formatter flags use uint32_t throughout;
LogLevel remains only the severity API. devkitARM chooses a one-byte LogLevel,
so casting combined severity/visibility metadata through that enum discarded
the 0x100 flag. Retained manual DEBUG records then became invisible at INFO.
No ring layout, file format or allocation changes are required by this fix.

M6-LOG-006 supersedes the HOME/START input mapping: START sets the existing
graceful-exit flag; only a complete L+R PAD chord requests manual diagnostics.
Its false-to-true edge and five-second cooldown use the existing trigger. Either
shoulder can be pressed first, and releasing either rearms it. START takes priority.
HOME MCU events are no longer consumed by the application. The top-screen File log
field is solely optional log-sink status; it is not storage-mount availability.

## Persistent runtime (M6-PERSIST-001, supersedes lifetime caps above)

M1/M2 begin_service(0) marks validated persistent transport. M2 tracks this with
an explicit service_active flag, separate from an optional finite diagnostic timer.
Bootstrap retains its initial deadlines. A completed validated scan may return
NO_NETWORKS/AP_NOT_FOUND and still enter service, preserving known identity and
firmware for startup discovery. Native clock/width selection remains one-shot.

Recovery does not require prior FTP service, does not count down an outage, and
has no boot retry/reset ceiling. Its finite 1/2/5 s backoff state and error allowlist
require clean owner teardown. Authentication failures never bypass verification;
each retry clears prior keys/state and reloads config with fresh entropy. Fatal
protocol/hardware/storage failures retain visible safe stops. Retry cancellation
uses the same UI pump; no state transition removes per-operation deadlines.

Recent attempt history is a 16-slot ring with independent boot aggregates and
64-bit attempt sequence/time. No logging structure grows with retry count. M3
samples the raw tick delta into wrapping 32-bit milliseconds, retaining fractional
ticks across calls; lwIP/FTP and the supplicant receive continuous time across
hardware wrap. The fixed-seed DRBG's extreme request limit fails closed for a new
association rather than overflowing its signed request counter. Existing bounded
allocators/queues, SD serialization, listener disposal and write relock remain.

## User-facing event ownership (M6-LOG-007)

A fixed 64-entry FtpEvent queue occupies the existing ARM11 FCRAM workspace.
Each record copies an enum, boot-unique 64-bit session ID, byte count/result and
at most one FTP_PATH-sized validated virtual path. Producers in the portable FTP
machine/raw TCP callbacks do no allocation, formatting or filesystem work. The
single ARM11 application pump dequeues at most eight per call; shutdown drains
remaining records. A full queue drops new telemetry with a 64-bit count and a
consumer WARN, without affecting data ownership or transfer results. No pointers
to command/PASS buffers, peer addresses or credentials are retained.

The M2Radio state object now also resides in that already mapped/reserved FCRAM
arena. It is solely ARM11 PIO state, not a DMA or ARM9 IPC buffer. The existing
one-time workspace zero/cache clean runs before first use; m2_run performs its
normal per-attempt reset. No controller, mapping, register or load-section change
is needed. This preserves the fixed CPU RAM/heap reserve while adding logging
code; linker/ELF checks continue to enforce both CPU and 2 MiB arena bounds.

## Address and socket event metadata (M6-LOG-008)

The raw IPv4 binding copies the control peer's four network-order bytes into
the newly reset session before queueing CONNECTED. Each event owns its address
copy, so draining it after slot reuse cannot associate a new client's address
with an old ID. Service-ready uses the current acquired lease and FTP port.
Socket callbacks enqueue bounded reason/result/port/state metadata; only the
application consumer formats it. Ordinary lifecycle is DEBUG, errors/rejections
WARN. No packet payload, credential or sequence-number capture is added.

## Configurable SD export (M6-ROOT-001)

The unified INI owns the real FTP root. Legacy radio configuration receives its
compatibility constant; it does not select storage. `FtpConfig.root` is bounded to
112 bytes including NUL, with canonical ASCII `sd:/.../` syntax. ARM11 checks each
existing directory component using ARM9 FatFs before starting FTP. Components
also use bounded parent enumeration because FatFs stat can echo an SFN instead
of its long name. Generated aliases are rejected; actual long names are accepted.
All stat/open/list/upload/publish/drop paths prepend the validated root. SD root
uses `sdmc:/`, never the drive-relative `sdmc:` spelling. IPC paths/results stay
in aligned FCRAM buffers; root checks occur only with no outstanding FTP owner.
At the operator's request, full-SD and config/firmware/log/payload roots are allowed.
Known sensitive roots and ancestors warn after startup configuration (before networking), with normal level
filtering. Defaults remain confined to sd:/ftp/. Other volumes remain unavailable.
Existing write authorization and no-overwrite semantics remain unchanged.

## Available DSP RAM

The operator authorizes using DSP RAM; this application does not run the DSP.
Pinned libn3ds `source/arm11/start.s:mapDspRam` already maps all 512 KiB at
0x1FF00000 with ARM ownership. `source/arm11/drivers/mmu.c` maps the first 508 KiB
as cached writable, execute-never memory; the final 4 KiB is an unmapped guard
before the AXI stacks. No additional hardware initialization is needed to use
this mapped space for data. The operator notes Luma accepts DSP RAM FIRM segments.
Current image/data remain in AXI and the existing FTP FCRAM arena; no new DSP
section was required for configurable roots. Future sections must reserve a
non-overlapping range, initialize it and account for the existing MMU attributes
(and cache coherency for any ARM9/shared use). Do not consume the guard page.
