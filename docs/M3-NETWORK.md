# M3: association, security and IP

Detailed source-review and experiment record. Milestone-specific pending/failure
labels below apply to those artifacts; use [status](STATUS.md), [architecture](ARCHITECTURE.md)
and [testing](TESTING.md) for current behavior and acceptance limits.

Current M3-014 overrides historical host-pool notes below: all native credential
modes generate SNonce from on-device entropy; `wifi_auth=passphrase` needs no
auth file. Plaintext UTF-8 `ssid=` is accepted alongside legacy hex (never both).
See ARCHITECTURE.md for current entropy and seed separation. The experiment
statuses below describe their original artifacts, not current acceptance.
M3-013 supplied bounded unavailable-AP evidence, superseding unrun M3-010;
M3-012 supplied AP-restart IP/idle-listener invalidation. No repeat of those
requests is needed. Historical revision descriptions remain for provenance.

M3-001 is **HARDWARE_PASS** for association/EAPOL-M1 reception in five logs.
One requested cold procedure was reported complete; the extra launches were not
individually reconfirmed as cold. **M3-002 HARDWARE_PASS** adds one reported cold
launch with transmitted M2 and a MIC-verified M3 on 3DS XL / Luma3DS 13.4 and two
TP-Link Omada EAP660 APs in WPA2/WPA3 mixed mode. SD checks and radio reset pass.
See [M3-002 result](../tests/hardware/M3-002.result.json). The AP's M3 arrived
about 19.866 ms after M2 submission; the scoped exchange took 255.685 ms.
It had 163 EAPOL bytes and 64 encrypted key-data bytes. No private frame bytes
were saved. This does not prove key-data processing, installed keys or IP.

**M3-003 HARDWARE_FAIL** validated/unwrapped key data, submitted M4/two key
commands/four synchronization points and received two IP/UDP frames. It stopped
at DATA_FORMAT on a 62-byte NWM body, 112.176 ms into DHCP WAIT, without a usable
lease. Both SD checks, radio reset and IP cleanup passed. The log captured no
declared frame length/SNAP/padding or pre-cleanup DHCP state, so ARP/ACK cannot
be inferred. See [M3-003 result](../tests/hardware/M3-003.result.json).

**M3-004 HARDWARE_FAIL** reached DHCP CHECKING, then rejected a SNAP mismatch:
body62, declared46, available46, no padding. Three IP frames/two UDP arrived,
one M4/two key commands/four sync points were submitted. SD/reset/IP cleanup
passed; no ready lease. The pinned lwIP CHECKING transition follows ACK handling,
but actual LLC/OUI bytes were not logged. See [M3-004 result](../tests/hardware/M3-004.result.json).

**M3-005 HARDWARE_PASS**: one reported cold launch reached BOUND10 and held
the lease2.017s before clean shutdown. Five non-SNAP LLC packets were discarded,
31 IP frames/one ARP/five UDP received, heap/pbuf/UDP final use0. M4/key/SYNC
submissions1/2/4; both SD checks pass. Nonce slot3 reserved. See the archived
[M3-005 result](../tests/hardware/M3-005.result.json). **M3-006 HARDWARE_FAIL**
passed ICMP and559 checked blocks/1,756,299 bytes each way, then stopped after
about198s at unsupported group-update-shaped EAPOL/FORMAT. Network cleanup and
SD checks pass. **M3-007 HARDWARE_PASS** completes ICMP and1631 blocks/5,118,359
bytes each direction over601s with matching SHA-256, two authenticated GTK renewals,
ACK/FIN completion and clean SD/resource shutdown. **M3-008 HARDWARE_FAIL**
stopped on an 11-byte disconnect after four incorrect-key M2 attempts, before
verified M3/keys/IP. **M3-009 HARDWARE_PASS** confirms the one-byte placeholder
and bounded rejection in 3.338 seconds, with no authenticated keys/IP and clean
SD/reset. **M3-010 superseded by M3-013**; the unrun probe tests an unavailable RAM-only scan target
while observing the configured AP. Full M3 also needs disconnect/IP invalidation.

## Runtime decision and source pins

Use **lwIP 2.2.1 raw API, NO_SYS=1**, on the existing ARM11 core-0 application
loop. No sockets/netconn API, fake locks or scheduler port. Interrupts capture
bounded events; all radio polling, security, lwIP input/timers/callbacks and UI
run in application context. ARM9 remains the sole filesystem owner.

- [lwIP STABLE-2_2_1_RELEASE / 77dcd25a72509eb83f72b033d219b1d40cd8eb95](https://github.com/lwip-tcpip/lwip/tree/77dcd25a72509eb83f72b033d219b1d40cd8eb95):
  reviewed opt.h, main-loop guidance, Filelists.mk, netif/Ethernet, DHCP, ACD,
  timers and memory ownership. 196 unmodified core/IPv4/Ethernet/header/notice
  files are indexed in libraries/lwip.upstream.json; BSD-3-Clause, licenses/lwip.txt.
  No upstream build scripts were run. Normal builds are offline.
- [Calico WMI](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/include/calico/dev/ar6k/wmi.h)
  and [supplicant](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/wpa.c):
  wire/security boundary reference, ZPL-2.1; no runtime/supplicant copied.
  Its DSi BIOS crypto/RNG and thread assumptions are not native 3DS integrations.
- [Android3DS Linux patch](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/linux.diff):
  active ath6k_legacy CONFIG_ARCH_CTR protocol reference, GPL-2.0. No Linux source
  or runtime imported. Patch SHA-256 is pinned in dependencies.json. Historical
  experiments/variant sweeps and raw-packet/credential dumps are not imported.
- [hostap_2_11 supplicant at d945ddd368085f255e68328f2d3b020ceea359af](https://git.w1.fi/cgit/hostap/tree/src/rsn_supp/wpa.c?id=d945ddd368085f255e68328f2d3b020ceea359af):
  reviewed M2/M4 flags, MIC-before-decrypt, RSN/RSNXE comparison, key installation
  and no reinstallation. BSD-3-Clause reference, no copied code.
- [MbedTLS 3.6.5 at the pinned Android3DS snapshot](https://github.com/Octoblimp/Android-Eclair-3DS/tree/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/third_party/telco_https/mbedtls-3.6.5):
  18 unmodified portable SHA-1/AES-128/prerequisite files in the historical
  libraries/mbedtls-sha1 directory. Exact hashes and Apache-2.0 license choice
  are recorded there and in licenses/mbedtls.txt. No TLS, PSA, RNG or assembly.
  Local HMAC/PRF/RFC3394/zeroize adapters are separate GPL-3.0-or-later files.
  [RFC 2202](https://www.rfc-editor.org/rfc/rfc2202.txt) and
  [RFC 3394](https://www.rfc-editor.org/rfc/rfc3394.txt) supply independent vectors.

IPv6 is the later requested extension. Ethernet remains below IP; use lwIP
address-family-aware types above it. Link-local addresses, ND, RA/SLAAC,
multicast reception, scoped addresses and dual-stack listeners/EPSV will need
implementation/testing. This probe enables IPv4/UDP/DHCP/ARP/ACD/ICMP/TCP.
The raw-IP PCB API, IPv6, DNS, IGMP, forwarding, fragmentation/reassembly,
sockets and netconn are disabled. Static IPv4 is still pending and is never
used as an implicit fallback for failed DHCP.

## Fixed radio profile and observed framing

M2 first validates all four ar6014-nwm-11264 blobs, identity/bootstrap and WMI
**230000eb / fields 2 and 3 / PHY 2**. Other combinations stop. Scan matches the
private SSID and chooses the strongest compatible BSS on a firmware-allowed
2.4 GHz channel 1–13. Require privacy, PSK AKM, CCMP pairwise/group, no mandatory
PMF. Optional PMF and a second SAE AKM permit explicit WPA2 selection; open,
TKIP and SAE-only are not fallbacks. Real calibration/regulatory settings remain.

Profile `nwm-host-auth1-cipher4-match8-passive`, observed in M3-001:

| Command | Body / purpose |
| --- | --- |
| SET_POWER_MODE 0x12 | Byte 2, max performance |
| SET_APPIE 0x3f | u16 type 3, u16 length 22, canonical CCMP/PSK RSN IE, spare byte; PMF off, no PMKID |
| SET_PROBED_SSID 0x0a | Index 0, SPECIFIC 1, length, zero-padded private SSID |
| SET_SCAN_PARAMS 0x08 | Existing passive discovery policy, 200 ms dwell |
| SET_CHANNEL_PARAMS 0x11 | Reserved 0, scan parameter 0, PHY 2, one observed allowed channel; six bytes |
| SET_BSS_FILTER 0x09 | ALL 1, reserved/IE-mask zero; eight bytes |
| SET_KEEPALIVE 0x3d | Byte 0 |
| CONNECT 0x01 | 52 bytes: infrastructure 1, dot11 open auth 1, NWM host-auth 1, cipher 4/zero length for pairwise/group, SSID/channel/BSSID, MATCH_DONE flags 8 |
| CREATE_PSTREAM 0x05 | 64 bytes: LE32 inactivity 5000 at 8, implicit TSID ff at 61, remaining bytes zero; class/priority/nominal PHY zero |
| DISCONNECT 0x03 | Empty, after finite probe; unconditional M1 cleanup follows |

Source locations in pinned linux.diff: WMI_DATA_HDR 33647, CONNECT 34125,
channel parameters 34599, connect event 35656, short disconnect receive 77516,
NWM APP-IE send 81583. Outgoing profile: ar6000_data_tx 47170, wmi_dix_2_dot3
76431, wmi_data_hdr_add 76532, wmi_implicit_create_pstream 76585 and
wmi_create_pstream_cmd 79607. Calico's 63-byte pstream is not substituted.
M3-002 validates this one 64-byte BE pstream/data path for EAPOL on this hardware.

RX uses NWM RSSI/info[2], 802.3 DA/SA/length[14], RFC1042 SNAP[8]. Require bounded
unaggregated frames, known connected service and valid HTC
trailer/credits. M3-001/002 EAPOL RX was endpoint 5 / info18. TX uses priority 0,
BE service 0101 (endpoint 2 here); RX priority/endpoint need not match TX.
M2 TX body is 145 bytes, M4 is 123; mailbox padding is zero to 128-byte blocks.
Failed submission does not consume credits. No DMA/IRQ or controller change.

The shared NWM/802.3 envelope has a fully present declared length <=1500.
M3-005 requires LLC's minimum3 bytes; recognized SNAP still requires8 and
AA AA 03 / OUI000000 before EtherType dispatch. Accept exact length, or only
zero surplus up to exactly Ethernet60 + NWM2 (62 bytes total, no FCS). With
surplus, common LLC length is3..45 and padding1..43; accepted SNAP length8..45
and padding1..38. Strip padding before Ethernet-II conversion/lwIP. EAPOL size,
MIC/replay/RSN/key validation is unchanged; no DIX/alternate-header guessing.
[RFC1042's Ethernet/MAC discussion](https://www.rfc-editor.org/rfc/rfc1042.txt)
describes minimum-frame padding outside protocol data. The pinned Linux patch's
active `wmi_dot3_2_dix` at line76836 removes SNAP without the former exact-extent
requirement; RX callers at47997/48027 establish the NWM path. No Linux code copied.

The M3-003 size62 initially suggested padding, but M3-004's declared46/available46
and SNAP rejection establish a different cause in that run. No padded frame
has been observed on hardware. The synthetic ARP28/SNAP8/padding10 fixture remains
host regression coverage. Nonzero padding and other surplus remain errors.

M3-005 checks common header/length/extent/padding before protocol dispatch.
Other LLC triples or SNAP OUIs produce NET_FRAME_SNAP, a counted discard in the
preflight, never an IP/auth input. Unknown EtherTypes were already ignored;
this applies the same ownership policy before EtherType decoding. The bounded
discard is not validation/implementation of the unknown protocol. Truncated
SNAP, invalid envelope/padding and auth/transport errors still stop. A discard
cannot set association/key/IP readiness, reset deadlines or retain packet data.
The exact protocol in M3-004 remains unknown; do not label it STP/LLDP.

Public fields add llc_snap (AA/AA/03 predicate), unsupported LLC/OUI counts and
last ignored-frame lengths/padding/predicates, retained across later accepted
frames. OUI/header/address/payload bytes are not logged. No receive-side reply,
protocol handler, crypto downgrade or new radio command is added.

## Authentication, key data and installation

Local auth workspace is fixed; EAPOL <=512 bytes. HMAC-SHA1/PRF uses the reviewed
primitive as required by WPA2. PTK48 is KCK16/KEK16/TK16, ordered MACs/nonces.
M1 checks state/destination/AP/descriptor, nonzero ANonce, zero MIC, key-info008a,
key length16 and bounded IE data. At most four Sdios; retries keep ANonce and never
lower replay. M2 uses key-info010a, key length0, replay/SNonce and canonical RSN IE
matching APP_IE. PMK is erased after PTK derivation.

Initial M3 requires a submitted M2, unchanged ANonce, strictly greater replay,
key-info13ca/length16 and 24..408 encrypted bytes divisible by eight. MIC is
checked before unwrap; errors are sticky and erase private state. AES-128 unwrap
checks the RFC3394 A6 integrity value and bounds all output. It accepts exactly
one AP-matching RSN IE, optional AP-matching RSNXE, one CCMP GTK KDE (index0..3,
16-byte key, reserved bits zero), and standard dd/zero padding. Retained scan
RSN/RSNXE must match exactly. Duplicate/unknown/truncated elements fail closed;
there is no parser relaxation or cipher downgrade to make an AP pass. CCMP IV,
RSC high bytes and reserved key ID are checked. A mismatch gets a distinct
RSN_MISMATCH; integrity failure UNWRAP; unsupported contents KEYDATA. Public
logs include size/last IE ID/index only, never bytes, replay or key material.

M4 is 99 EAPOL bytes, key-info030a, key length/nonce/key data zero, copied replay
and HMAC-SHA1-128. It is submitted before keys, following the reviewed hostap
ordering. A duplicate M3 may retain or increase replay but must otherwise match
the prior authenticated frame; only replay/MIC changes are allowed. It resends
M4, never unwraps/reinstalls keys or resets packet counters. Maximum four Wifis.
New ANonce, M1 after readiness, changed pairwise key data or unsupported rekey stops
this finite experiment. It is not a complete long-running supplicant yet.

**New M3-003 hardware hypothesis:** key command and cross-endpoint ordering.
The active Linux `wmi_addKey_cmd` (79248), packed command (34170), and
`ar6k_cfg80211_add_key` (60348) define cmd0x16 with 51 bytes: index@0, AES wire
type4@1 (not generic enum8), pair/group usage0/1@2, key length16@3, RSC8@4,
key32@12 (unused half zero), initialize TSC/RSC flags3@44, peer MAC6@45.
Pairwise slot0 uses TK16, RSC zero and AP MAC; group uses the GTK KDE index,
received RSC and zero peer MAC. These are volatile operational key commands.

Active `wmi_cmd_send` (78695), `wmi_sync_point` (79497), and `wmi_dataSync_send`
(79470) implement SYNC_BOTH. Before and after each key, send WMI cmd4 with BE
bitmap1, then the two-byte NWM SYNC body `{0,2}` on BE. Four sync points surround
two key commands. Calico's unfinished synchronization TODO is not imported.
HTC credits/command submission alone do not prove target execution or an air
acknowledgment; successful encrypted DHCP is the end-to-end observation sought.
Each initial key command can be emitted once. Erase TK/GTK after successful
submission; M3-007 retains KCK/KEK for group renewal and fingerprints submitted
GTKs to prevent reinstallation. Erase everything on
return and hold the radio reset through existing M1 cleanup. No persistent key,
EEPROM, calibration, NAND or bootloader writes occur.

## lwIP interface, resources and lifetimes

One static netif/DHCP state, one private 32 KiB lwIP heap, eight 1536-byte RX pool
buffers, eight pbuf headers, two UDP PCB slots, eight timeout slots, eight ARP
entries, four output slots of1506 bytes. TCP has three PCBs, one listener,32
segments, MSS1024, RX window4096, TX buffer8192, send queue32, no out-of-order
queue. No libc allocation or unbounded post-startup heap growth. Alignment8 is explicit on host/target. All counters and high-water marks
are public and sampled before RX buffers are freed. Cyclic timer allocation remains bounded (TCP may retain one pending timer
until its next tick); UDP/TCP/RX/heap/queue ownership must return to zero.

The radio-to-port adapter converts NWM/802.3/SNAP to Ethernet II for IPv4/ARP
only, copies to a bounded pbuf, and transfers ownership to ethernet_input on
success. Failure frees it. MTU1492 ensures SNAP8 fits length1500; no fragmentation.
Output callbacks copy pbuf chains into the four-slot queue, returning ERR_MEM
when full. They never call radio, filesystem, UI or blocking code. The application
borrows the queue head until successful synchronous SDIO submission, then clears
it. RX while waiting for credits may append but cannot remove that head. Stop
invalidates borrows and clears the queue; queued/submitted/discarded/byte counts
are distinct from air reception or TCP acknowledgments (separately counted by the raw sent callback).

DHCP and ACD use sys_check_timeouts from the application loop, wrap-safe supplied
milliseconds and a per-attempt seed from the device-generated nonce (M3-014). The xorshift expansion
is only for DHCP XID/ACD timing, not security nonces, keys or TCP ISNs.
The port uses DHCP only, no AutoIP/static fallback. M3-004 preserves the DHCP
state before stop and a bitmask of sampled states, since stop resets it to OFF.
Pinned lwIP state IDs include REQUESTING1, SELECTING6, CHECKING8 and BOUND10;
bit N means state N was sampled, not a received DHCP message-type counter.
Readiness requires a DHCP
lease, up/link state and usable unicast address (no zero, loopback, multicast or
broadcast). ARP conflict detection precedes use. The last lease is displayed on
the local screen after close but omitted from logs.

Stop disables linkoutput first, closes/aborts owned TCP state, stops DHCP/ACD, then administratively downs the
netif to free even an ARP-pending release packet, removes the interface and
clears addresses/output. No DHCP release delivery is promised. Link loss,
protocol/transport errors, cancel and deadline use the same cleanup. A stopped
port can restart its cyclic timers at a new caller clock epoch; no old IP/session
survives. The target performs one attempt per boot, with no automatic reconnect.

Association10s, first EAPOL6s, M3 response6s, credit1s and DHCP25s remain.
RX polls20ms. Historical finite DHCP fixtures retain35s total/two-second hold.
M3-006 replaces the hold with TCP: client120s, consumed/ACKed progress30s,
closing5s, total service15min. M1/M2 permit a one-shot <=15min service epoch only
after successful scan; bootstrap45s/60s and command250ms remain unchanged. An
expired deadline cannot be revived. Independent clocks and cancellation remain
active. All exits close IP before radio cleanup/SD recheck. B cancels; START
cancels/exits. No automatic reconnect, static-IP fallback or rekey bypass.

## Private input and entropy

Existing M3-002 auth material was reused through M3-009. M3-010 does not read it.
The M3-002/003/004/005 logs show ordinary-reboot reservation advancing slots0/1/2/3.
For initial setup, tools/setup_auth.py prompts for an 8..63 ASCII WPA2 passphrase
without echo, failing if hidden input is unavailable. PBKDF2-HMAC-SHA1 with
SSID/4096 derives PMK32. Python secrets/host OS randomness supplies pool ID16 and
32 independent SNonce32 values. Console PRNG quality is not assumed; no clock
seed. Python's immutable strings cannot be guaranteed erased; the helper is
short-lived. Its default writes only a derived PMK; M3-011's explicit
`--plaintext` option writes a private passphrase file instead. Both are sensitive.

Private auth layout remains1148 bytes: magic FFM3AUTH[8], version/SSID
length/nonce count/key-source bytes8..11, ID16@12, zero-padded SSID32@28,
key field32@60, nonces1024@92, SHA-25632@1116. Version1, length1..32, count32.
Source1 is backward-compatible: require a nonzero PMK in the key field. Source2
(M3-011) requires that field to be entirely zero and reads m3-psk.txt separately.
Old payloads reject source2. Both modes still require durable nonce reservation;
no time-derived entropy or zero-PMK fallback is introduced. Digest detects
corruption, not malicious modification. Require SSID binding, nonzero ID and
unique nonzero nonces. Private inputs are excluded from source/build/bundles.

Before radio startup ARM9 CREATE_NEW reserves nonce-<pool-id>-<slot>.used, writes
one byte, synchronizes/closes, then releases selected material. Existing markers,
including partial ones, permanently consume a slot. Never delete markers. Up to
32 slots and five-second selection deadline between bounded filesystem calls;
no preemption of in-flight FatFs writes. Storage/error/cancel returns zero material.
This setup-authorized write is independent of A/log opt-in. No missing/invalid or
exhausted input reaches the radio. Runtime buffers are fixed and zeroized.

Use --renew after exhaustion, unexpected power/storage failure or restoring an
SD snapshot; FAT durability across power loss is not guaranteed. Renewal replaces
only a recognized auth file after temporary write/sync/readback and retains all
markers/logs/config/firmware. Ordinary reboots skip reserved slots. This manual
pool suits the bounded test; continuous reconnect needs replenishment policy.

## Validation and remaining gate

ASan/UBSan runs the actual auth, credential, preflight and lwIP code. Independent
Python hashlib/hmac/cryptography fixtures cover full M3/M4, mixed PSK/SAE RSN and
RSNXE, RFC3394, corrupt wrap/MIC, missing/duplicate GTK, RSN/RSNXE mismatch,
padding, replay and no reinstallation. Optional fixture generator is host-only;
cryptography is not a normal build/test dependency. Fake transport tests check
exact M4/key/SYNC ordering, duplicate M3, DHCP success/timeout, link loss and key
submission failure. Real lwIP tests send synthetic DHCP offer/ACK, wrong XID,
ARP conflict, invalid lease and ICMP echo, saturate queues, cross timer wrap and
verify zero outstanding packet/UDP/heap resources at close. 20000 additional
malformed Ethernet inputs supplement existing auth/M3/M2/config fuzz suites.
All test data is public/synthetic, not private captures or a hardware pass.

M3-004's padded-ARP conversion regression failed on the former exact-length
implementation and passes with bounded trimming. Tests cover every short declared
length, truncation, wrong surplus extent, each nonzero padding byte, bad SNAP and
headers, output capacity and diagnostic reset. Actual preflight plus lwIP accepts
the synthetic padded ARP during ACD and obtains a lease; a nonzero-padding variant
stops with DATA_FORMAT/PADDING and preserves CHECKING before full cleanup.

M3-005's synthetic unrelated-LLC-during-ACD regression reproduced the former
DATA_FORMAT failure. It now obtains a lease while counting/discarding LLC and
unknown-OUI frames; IP/auth receive none of those bytes. Short LLC/SNAP bounds,
metadata reset and invalid envelope/padding precedence are tested. Sustained
unsupported traffic cannot starve DHCP/ACD/hold timers or defer the DHCP timeout.

Current TEST_REQUEST asks for one short cold incorrect-key probe, saved log and
safe exit. M3-007 passed the ten-minute stream and two GTK renewals after
M3-006's failure. Full M3 also needs bounded/distinct wrong-password and
unavailable-AP failures, IP/session invalidation and observed resource stability.
A timeout alone does not prove a wrong password. Other consoles/APs/profiles and
IPv6 remain unverified. FTP stays gated.

## M3-006 memory stream wire protocol

TCP port50003, one accepted session, trusted LAN. No FTP/filesystem commands or
arbitrary echo. This local GPL-3.0-or-later codec is shared by target and host
tests; SHA-256 is the existing pinned TinyCrypt implementation. All integers are
little-endian32 unless specified. Target greeting16: ASCII `FFM3RDY1`, block
maximum4096, minimum duration600000ms. A header48 contains magic8, sequence4,
length4, SHA-25632. Client `FFM3BLK1` is followed by1..4096 deterministic bytes:
`((offset*73+19) ^ (sequence*29) ^ (offset>>8)) & 255`. Sequence starts0 and must
increase exactly. Header hash, every data byte and aggregate SHA are verified.
Response `FFM3ACK1` carries the same sequence/length/hash and the checked data.
Only one request is outstanding; the client validates returned bytes and hashes
independently with Python hashlib. Short final/nonaligned blocks are supported.

Client `FFM3END1` carries completed block count, total bytes and aggregate hash
with no body. The console rejects an early finish (<600000ms from first block
header), zero blocks, count/hash mismatch or trailing input. `FFM3DONE` echoes
those public completion fields. Client half-closes and waits for EOF; console
waits for all application bytes ACKed, peer FIN and TCP closure. At most1GiB and
262144 blocks keep counters bounded even for tiny blocks. Separate counters
track received, consumed, queued, ACKed and validated payload; none means an SD
write. Per-boot secret TCP ISNs, lifetimes and teardown are specified in
ARCHITECTURE.md, with pinned source/RFC provenance in REFERENCES.md.

The client runs601s with socket/whole-message deadlines, checks ICMP with the
host's ping tool, emits progress every30s and creates one explicit new JSON report.
It records OS/Python, timing, byte counts and matching upload/download/final
SHA-256, never IP addresses or secrets. Error/hash/cancel/partial ICMP results
return a failing status. CLI has no shortened-duration option. Host-only codec
fixtures use an explicit0ms test setting that is absent from the hardware CLI.

Host coverage includes actual lwIP SYN/ACK/data/FIN, a simulated >10min run,
zero-window backpressure and reopening, second-client rejection, RST, idle/total/
client deadlines, link teardown with retained/refused buffers and half-open PCBs.
The Python hashlib client exchanges with the production C codec through a
host-only byte-pipe adapter. It is not a substitute TCP implementation; actual
lwIP is tested separately. Fragmentation/truncation, hash/pattern/sequence/length
errors, wraparound duration,262144-block/1GiB limits and20000 malformed messages
are covered. ASan/UBSan are configured to stop on every finding. Host fake clocks
do not establish electrical timing, radio reliability or a physical ten-minute pass.

## M3-007 bounded WPA2 group renewal

M3-006's saved frame metadata was131 EAPOL bytes, descriptor2, key-info1382,
key length0 and wrapped key data32. This matches RSN group-message1, but its
MIC was not checked in that build. Independent synthetic AES-wrap/HMAC fixtures
reproduce FORMAT on the immutable issued source; the new path passes.

After initial M4 and both keys, require descriptor2/flags1382, key length0,
zero CCMP IV/reserved fields, MIC under retained KCK, nondecreasing replay and
bounded RFC3394 unwrap under retained KEK. Equal replay requires a byte-identical
authenticated last group request. Accept one16-byte GTK KDE, index0..3, optional
dd/zero padding; PMF/IGTK and unknown KDEs remain unsupported. Ignore GTK's Tx
bit when a pairwise key exists, following hostap's workaround. Group message2
is99 bytes, flags0302, length0, copied replay and MIC, no KDE/nonce. The GTK
comes from authenticated AP data; no fresh host randomness is required for
this exchange. Pairwise rekey still needs entropy/lifecycle work and fails closed.

Before group message2, submit the existing NWM SYNC/key/SYNC sequence using the
received index/RSC. Freeze group-key ownership while waiting for credits;
duplicates may advance response replay/MIC, never replace an in-flight key.
After submission, erase plaintext GTK/RSC. Track the initial GTK plus at most15
new keys using20-byte HMAC-SHA1 fingerprints under private KCK and four slot
bindings. A key still in its slot is acknowledged without another key command;
reuse after retirement or in another slot fails GTK_REUSE. This prevents replay
counters resetting through reinstallation. All history is erased at stop.

At most64 group requests per association; bounds fail GROUP_LIMIT. A transaction
has a6s independent-clock deadline, unchanged1s credit waits and250ms SDIO commands.
The overall15min timer is never renewed. During updates, IP input and lwIP/TCP
timers continue; IP TX stays in the existing four slots until ordering completes.
Restore the prior DHCP/TCP stage without changing its original timestamp.
Errors/cancel invalidate TCP/IP, clear secrets and reset radio. No filesystem I/O.
Public diagnostics add group received/MIC/key/reply/duplicate counts, lengths,
index/history count, transaction count and last/max elapsed ticks.

Host tests cover retransmission before/after key submission, same-slot rotation,
retired/aliased GTK rejection, MIC/replay/unwrap/KDE errors, pending-key immutability,
limits/truncation and20000 malformed group inputs. Actual preflight/lwIP fixtures
check SYNC/key/SYNC/reply order, IP input during credit waits, a live TCP listener,
failed key/post-SYNC submission, credit/total deadlines, cancel and zero resources.
Prior actual-TCP/ten-minute fake-clock tests remain. M3-007 subsequently passed
two authenticated renewals during its complete physical ten-minute stream.

## M3-008 incorrect-key failure probe

This dedicated native artifact uses the configured known AP and existing auth
input. After validation/durable nonce reservation, wifi_bad_pmk_init copies PMK32
to a fixed local buffer and flips bit0 of byte0. If that would be all-zero, it
uses byte0=2; the result is always nonzero and different from the original.
It initializes the normal auth engine with that key, then zeroes the temporary.
Original input is unchanged and erased at its usual boundary. There is no
alternate credential file, disk secret backup, AP change or security bypass.

The normal PMK/PTK/M2 implementation produces the actual incorrect MIC for the
real AP. The native branch disables DHCP/TCP and the service extension. If M3
unexpectedly verifies, preflight returns UNEXPECTED_AUTH before M4/keys/IP.
auth_rejection_probe cannot be combined with DHCP/TCP flags. Expected rejection
requires association, a submitted M2, no verified M3/M4/key/SYNC, plus AUTH_TIMEOUT,
validated DISCONNECTED or authentication MIC/RETRY_LIMIT/NONCE_CHANGED failure.
No-AP/cancel/credit/frame/transport errors do not qualify. Underlying errors are
retained; the final dedicated check reports pass only with healthy SD/radio
cleanup and no IP/TCP startup. A normal-run timeout is not a password diagnosis.

Authentication stays6s, initial EAPOL6s, association10s, credit1s, overall M3
20s; M2 bootstrap45s and M1 continuation60s remain. Fresh nonce reservation uses
the existing per-boot workflow; no nonce is repeated just because auth fails.
One cold launch needs no client. Public logging adds only test/substitution/
expected-rejection booleans. This tests wrong credentials at the derived-key
boundary; passphrase parsing/PBKDF2 retains its separate host evidence.

Host fixtures verify the produced incorrect M2 against the correct AP KCK from
independent vectors; silence/deauth/retries/new-ANonce/bad-MIC lead to bounded
rejection. Tests also reject false positives for no-AP/cancel/credit errors and
unexpected successful auth, and prove no key/IP startup, original-input preservation,
secret clearing and clock wrap. No new wire layout or operational command.

## M3-008 failure and M3-009 disconnect retry

**M3-008 / HARDWARE_FAIL:** matching build m3-debug-ed8bac440c8b and one
9,920-byte saved log. The configured AP was selected on channel 1; association
and four M1/M2 exchanges occurred, then event1003 with an 11-byte payload hit
EVENT_FORMAT. Authentication elapsed 3,283.122 ms; radio continuation elapsed
7,986.542 ms. No M3 MIC was verified, no M4/key/SYNC was submitted, and IP/TCP
never started. Both SD fixture checks passed and the radio was quiesced with
all ten credits available. Slot 7 was reserved. Eight markers were present on
remount; they cannot establish results or cold status for unsaved attempts.
Normal-boot/log-close details were not separately reconfirmed in this report.
See [result](../tests/hardware/M3-008.result.json) and
[sanitized log](../tests/hardware/M3-008-run-0.log).

The pinned full disconnect struct has ten fixed bytes plus assocInfo[1]. Its
donor receiver bounds the declared association tail by the available length.
The local equality check was too strict for a zero declaration plus placeholder.
M3-009 accepts only declared length or declared length plus one; truncated or
larger unexplained tails remain EVENT_FORMAT. Compact 7/9-byte events retain
their existing handling. Reason/status and length metadata are cleared per
event, so malformed events cannot display values left by an earlier event.
Only public lengths/layout and validated reason/status are logged.

The old log lacks the declaration and contents. M3-009 later confirms the
predicted declared0/available1 form; M3-008's own bytes remain unavailable. A synthetic 11-byte candidate fails on the
issued parser and passes after correction. Host tests cover all 256 possible
tail declarations, exact/one-extra lengths, adjacent truncation/excess, compact
forms and stale-field reset with ASan allocations. Actual preflight tests cover
four wrong-key Radios then a full disconnect, malformed events that must not count
as expected rejection, and full disconnect after DHCP with IP/resource cleanup.
No classifier, security, radio timing, AP configuration or credential change.

**M3-009 / HARDWARE_PASS:** one reported cold retry with the same bad-key probe,
no client. Final stage BAD KEY CHECK PASSED; four M1/M2 exchanges then valid
DISCONNECTED in 3,338.103 ms. Full payload11, declared0/available1 confirms the
placeholder form; reason4/status2 are retained without treating them as an
independent password diagnosis. Channel11, nonce slot8. No M3 MIC, M4/keys/SYNC
or IP/TCP. Both SD checks pass, radio quiesced, all ten credits available. The
operator's Done covers cold/direct-Luma/no-HOME, A/LOG CLOSED0, START/normal boot
and remount; those external steps are reported, not proven by the log. See
[result](../tests/hardware/M3-009.result.json) and
[log](../tests/hardware/M3-009-run-0.log). M3-007 traffic pass remains preserved.

## M3-010 unavailable-network check

The native diagnostic uses a fixed, non-secret32-byte test SSID in a separate
RAM config. If it exactly equals the saved name, its last character changes.
The original parsed configuration remains untouched; no auth input or nonce
reservation is needed because this diagnostic never reaches association. The
ordinary passive M2 scan uses the test target and returns its actual error.
The ordinary M3 scan observer sees the same successfully decoded WMI messages
with the original configured SSID as a positive witness. No packet is hidden
or rewritten. M3 selection metadata in this test therefore describes only the
configured witness, not an association attempt.

Pass requires firmware/HTC/WMI/channel readiness, successful completed scan,
AP_NOT_FOUND, nonzero AP/BSS observations, zero test matches, and a known compatible
configured AP with the expected profile. Timeout, no networks, cancellation,
malformed frames, transport errors, missing witness or unexpected target match
cannot pass. M3 association/auth/IP/TCP are never entered, including after an
unexpected successful target match. The outer native check also requires SD
health, radio quiescence and no credential reservation or IP/TCP startup.

The public log adds test/substitution/witness/expected-absence/skipped-auth
fields. No test or configured SSID bytes, BSSID, credentials or nonce bytes are
logged. All transient radio frames and scan identity buffers are cleared at
return, including scan-error paths, while public counters remain for diagnosis.
There are no new radio commands, operational settings or timer extensions.

Host coverage includes config lengths1–32, missing/invalid/aliased arguments,
coincident test-name handling, input preservation, actual WMI/RSN parsing with
independent matching targets, absent/matching target and positive-witness rules,
and distinct scan/error/cancellation classification. Existing actual M2 fake
controller covers AP_NOT_FOUND, NO_NETWORKS, scan failure/timeout, cancellation
and wrap-safe deadlines; all previous network/auth/parser tests remain enabled.
Hardware confirmation is one short cold launch with the AP left available;
physical AP power loss and disconnect/IP cleanup are not inferred from this test.


## M3-011 optional plaintext input

The source returns to ordinary traffic mode (negative diagnostic flags both0).
The separately issued M3-010 remains the absent-network test. New credential
source2 reads sdmc:/3ds/firmftp/m3-psk.txt, validates printable ASCII8..63 bytes
plus optional final LF/CRLF, durably reserves a nonce, then derives the PMK on
ARM11 using4096 PBKDF2-HMAC-SHA1 iterations and the configured SSID. A30s deadline
and cancellation/UI checks every32 HMACs bound the work. Source1 keeps the prior
pre-derived PMK path. No library forks, entropy substitution, fallback key,
regulatory change or security downgrade were introduced.

The private PSK buffer is a fixed96-byte cache-aligned native read buffer; key
work and existing crypto routines retain their ordinary stack temporaries. The
PSK input, PMK output on failure and intermediate buffers are explicitly wiped
on return, but crashes during processing may expose them in raw stack/register
screens. Public logging adds only passphrase_derived. Host tests validate real
portable derivation/parser/reservation logic and the provisioning helper, not a
replacement credential implementation. WPA2/DHCP/ICMP with source2 remains
HARDWARE_PENDING; it does not reopen or replace the already recorded M3-007
stream evidence and does not complete the missing M3 link-loss gate.


M3-014 hardware update (2026-10-09): **HARDWARE_PASS**, one reported cold launch
using device entropy/passphrase mode, WPA2/DHCP/three pings, one GTK renewal and
clean local shutdown. 64 samples collected in 1.115 ms, no host nonce reserved.
See [result](../tests/hardware/M3-014.result.json). This supersedes the earlier
HARDWARE_PENDING status for this path, without establishing an entropy rate,
lane independence or a cross-boot statistical claim. M3 is covered across
recorded revisions; M4 FTP and later reconnect/active-transfer recovery remain.

## M4-003 full-size native frame correction

M4-002 stopped in FTP SERVING at DATA_FORMAT/SIZE with a1524-byte data body.
The old1516-byte envelope limit combined a1492-byte IP MTU with10 bytes of
conversion overhead. It also capped the NWM MAC length at1500, incorrectly
including SNAP in the Ethernet payload budget. That is a host bound error:
normal NWM frames permit1500 IP+8 SNAP+14 MAC+2 NWM=1524. The new IP MTU is1500,
Ethernet maximum1514 and NWM maximum1524; the declared length may reach1508.
TX and RX buffers are enlarged consistently. TCP MSS1024/windows are retained.
Endpoint maximum1536 and credit-size1544 already accommodate this envelope.

SOURCE_REVIEWED: pinned Android3DS linux.diff `WMI_MAX_NORMAL_RX_DATA_FRAME_LENGTH`
and `WMI_MAX_TX_DATA_FRAME_LENGTH` explicitly include1500 plus WMI/MAC/SNAP headers;
`wmi_dix_2_dot3` sets length to Ethernet payload plus SNAP. The active
`N3DS_AR6014_NWM_RX_8023_BOUNDS` path validates the declared length against bytes
available after the NWM/MAC headers. See REFERENCES for the commit and patch hash.
No Linux code was imported. The logged frame's content is still unknown because
SIZE was rejected before reading its header; do not label it captured IPv4/UDP.

HOST_TESTED fixtures cover full1524-byte frames, truncation at1516–1523,
1525-byte rejection, declared1509 rejection, extent/padding/type/OUI checks,
insufficient output capacity, exact payload conversion and actual lwIP input in
FTP SERVING. Oversized envelopes now preserve only public length metadata.
M4-003 hardware regression is pending.
