# Historical snapshot — docs/REFERENCES.md

Archived before documentation consolidation. Statements describe earlier work;
use the [current documentation index](../INDEX.md) for current behavior.

# Source provenance and licenses
  
M0-SOURCE-001 and M1-SOURCE-001 / SOURCE_REVIEWED. Exact versions are in dependencies.json;
libraries/libn3ds.upstream.json records file hashes of the unmodified snapshot.
The reference symlink outside the workspace was read only and was not modified.

| Source / pinned revision | Reuse and evidence | License |
| --- | --- | --- |
| [open_agb_firm 401c3df](https://github.com/profi200/open_agb_firm/tree/401c3dff900f658d3edf77ababcfaf5dca54a0a8) | Reviewed .gitmodules, Makefiles, CPU main and linker scripts. Built unmodified before changes; adapted CPU Makefiles/specs/linker scripts | GPL-3.0-or-later; LICENSE.txt |
| [libn3ds ccbb6a9](https://github.com/profi200/libn3ds/tree/ccbb6a94d60bea2e6a1901263251636b192bad3f) | Vendored snapshot; native startup, MMU/cache/interrupts, kernel bookkeeping, timers, display, MCU/I2C, PXI, SD and filesystem glue | GPL-3.0-or-later with retained per-file notices and exceptions below |
| [FatFs 1cb54bc](https://github.com/WonderfulToolchain/wf-fatfs/tree/1cb54bc00235c93b33c76b0de4267bc10015562d) | libn3ds's exact nested pin; source unchanged. Single SD volume, no NAND filesystem API | ChaN permissive FatFs license in libraries/libn3ds/libraries/fatfs/LICENSE.txt |
| [libctru notices 9b55eda](https://github.com/devkitPro/libctru/blob/9b55eda44cf80b971503991e0c78f9bc8fe50425/README.md#license) | Donor console and memory allocator/rbtree provenance. This pin verifies notices, not a replacement dependency. Donor allocator update also identifies libctru in libn3ds commit 447a525edddd5748cefdb254bd93d15a745f2c85 | zlib; licenses/libctru.txt; inherited and local changes are marked |
| [Luma-derived formatter at donor pin](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/source/arm11/fmt.c) | ee_printf writes to the native console; newlib printf is not its output interface | GPL-3.0-or-later plus stated 7.b/7.c terms; embedded Michael Ringgaard BSD-style notice; licenses/formatter-notice.txt |
| [ctr_firm_builder 3dd773d](https://github.com/derrekr/ctr_firm_builder/tree/3dd773dfe331962d073876b26ddcd38b3e79294e) | Reviewed deterministic FIRM packing layout and host Makefile; pinned CI recipe. Existing local executable separately SHA-256 recorded, not claimed built from this commit | GPL-3.0-or-later, bundled PolarSSL notices; host tool only |
| [dma330as 61a8748](https://github.com/profi200/dma330as/tree/61a8748b67eabc74b76af93af9bb3fcf83d5667e) | Reviewed host Makefile; pinned CI prerequisite. M0 does not add DMA programs | GPL-3.0-or-later; host tool only |

The base's inih r62 (26254ee9de7681f8825433415443e7116ff24b98, BSD-3-Clause)
and lodepng (344b4b442d0de0787a999724dd6569461a00c92c, zlib) pins were included
in the unmodified reference export. Neither is used in firmftp.

M4-007 uses the default `include/arm11/font_6x10.h` packaged in the pinned
libn3ds. The header and `source/arm11/console.c` match their unmodified upstream
hashes; the console font override is removed. The renderer retains 6x10 cells,
53 columns and 24 rows, with the donor's original byte-to-glyph mapping.
The Proggy Tiny source, generated override, generator and dependency entry have
been removed from the current source. Historical M4-006 bundles retain their
original MIT notices and provenance. See the font compatibility review below
for the U.S. typeface-data distinction; the firmware remains GPL-3.0-or-later.
The diagnostic code uses
newlib/libgcc supplied by the recorded devkitARM toolchain; those runtime
components retain their own upstream licenses/runtime exception, not this
project's GPL notice. The compiler/toolchain is an external build requirement.

## Local changes to the donor

`patches/libn3ds-m0.patch` contains changed-file diffs;
`patches/libn3ds-changes.json` records modified files; the upstream font is unchanged. The vendored tree is
the build input; builds do not reapply patches. Changes: early monotonic clock and
hardware deadlines; mount after display; no codec/HWCAL load; short ARM9 PXI ISR
with one queued request; bounded event waits; SD PIO and corrected multi-chunk
buffer byte advance; diagnostic panic output. M3-011
restores bounded stack dumps and ARM9 cleanup/key shutdown at the user's request
(details in ARCHITECTURE.md). Storage controller placement, MMU and startup ownership remain the
donor's. Inspect ARCHITECTURE.md before expanding any of these interfaces.

## Facts and open questions

- [TMIO source](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/source/drivers/tmio.c) resets all configured controllers, disables SDIO and applies automatic CMD12. M0 keeps that base mapping for SD only. It is **not** an SDIO implementation or a safe recipe for resetting a radio controller later.
- [Mapping](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/include/drivers/tmio_config.h), [PXI](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/source/drivers/pxi.c), and [ARM9 disk glue](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/source/arm9/fatfs/diskio.c) justify ownership and cache-boundary handling. Only SDMMC_DEV_CARD is requested by FatFs.
- [ARM11 timer](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/include/arm11/drivers/timer.h) and [ARM9 timer](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/include/arm9/drivers/timer.h) supply widths, clocks and prescalers. Moving time and responsive input passed M0-001; independent timer accuracy and hardware fault-injection tests remain unverified.
- Native display initialization precedes any reliable text. A blank screen is not proof of an SD or radio failure. M0-001 isolates boot/display/timer/SD before radio changes.
- M1 pins and reviews Calico 81b75e314d57ed1784545e28554e567f26f572f1 and Android-Eclair-3DS 3227b806deb5bd1a3ba1a03fb4fc94a5bab23162. See [M1-SDIO](../M1-SDIO.md) for exact file citations, licenses, operational-write inventory and timing hypotheses. Calico's ZPL-2.1 reference algorithms are acknowledged in licenses/calico.txt. No Linux code or donor networking runtime is imported.
- M1-SOURCE-002 checks the [Linux CIS parser at 7071ec29](https://github.com/torvalds/linux/blob/7071ec29fd3ebd55d00a70cb6482e98d4702c5f2/drivers/mmc/core/sdio_cis.c) against pinned Calico after M1-001's zero-length rejection. Empty unhandled tuples are skipped and link 0xff ends the chain; minimum lengths are tuple-specific. GPL-2.0-or-later reference only, no imported code. The failing tuple ID was not captured; see M1-SDIO for evidence limits and the synthetic regression.
- M2-SOURCE-001 inspects the active NWM upload path and transport, exact firmware profile, GodMode9 extraction, compression bounds and calibration reader; see [M2-RADIO](../M2-RADIO.md) and [FIRMWARE](../FIRMWARE.md) for pinned file citations and limits. At M2, lwIP and FTP still needed milestone-specific inspection; M3-SOURCE-003 below pins/reviews lwIP. SDIO identity and source review are not physical firmware/scan evidence.


## M2 additions

| Source / pin | Use | License / import |
| --- | --- | --- |
| [TinyCrypt cf24c90](https://github.com/intel/tinycrypt/tree/cf24c907a61c01bc2c4e1ee0ae24457c27a840a2) | SHA-256 for runtime firmware integrity | BSD-3-Clause; sha256.c, utils.c and three headers unmodified; exact hashes in libraries/tinycrypt.upstream.json, license in libraries/tinycrypt/LICENSE and licenses/tinycrypt.txt |
| [GodMode9 f3b9ec7](https://github.com/d0k3/GodMode9/tree/f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2) | Decrypt-copy menu workflow and backwards-LZSS bounds/offset review | GPL-3.0 reference; no source/runtime imported |
| [Android3DS extractor 3227b80](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/scripts/extract_n3ds_firmware.py) | Exact four-blob digests/lengths and NWM pointer-pair layout | Apache-2.0 source/specification reference; local strict extractor, no redistributed firmware |

The pin for Calico is unchanged. M2 locally implements its documented wire
formats with deadlines and validated lengths/credits. Calico's unbounded waits,
heap/thread integration and firmware-upload placeholder are not imported.
The Android3DS active Linux code establishes additional 3DS-specific sequence
and ABI facts, not a portable bare-metal driver. No Linux file has been copied;
its historical comments are not used to override the selected active code.
The exact active functions and GBATEK specification sections are enumerated in
M2-RADIO.md. M2-001 now provides five local cold-launch observations through
firmware validation, BMI identity, helper/upload/handoff and board-flag/header
checks. These do not independently verify every calibration value. The first HTC
message was rejected in that build. M2-003 subsequently passed protocol readiness
on one confirmed cold launch. M2-005 subsequently completed the configured scan
and found the known network on one reported cold launch. M2-006 adds four more
passes of the identical artifact, satisfying the M2 repeatability target. This
does not establish authentication, traffic or other hardware support.

For M2-002's diagnostic field allowlist, Calico's pinned `include/calico/dev/ar6k/htc.h`
defines the eight-byte READY payload; the pinned Linux patch's `HTC_READY_MSG`
and `HTC_READY_EX_MSG` describe eight- and ten-byte forms. The existing local
profile accepts exactly eight bytes. Whether the hardware reports a different
length, unsupported field or bad header was unknown until M2-002. That log
confirmed eight-byte READY with target capacity 22 and rejection of that field.
M2-003 follows the pinned Linux `HTCWaitTarget` / `HTCConnectService` separation:
accept target capability and validate every actual endpoint against host storage
before access. This changes neither the accepted READY layout nor buffer sizes.

M2-003 confirmed the capacity correction and five service assignments on hardware.
For M2-004, the channel-reply format is cross-checked against
[Calico's pinned WMI header](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/include/calico/dev/ar6k/wmi.h#L346)
and `WMI_CHANNEL_LIST_REPLY` / `wmi_channelList_reply_rx` in the
[pinned Linux patch](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/linux.diff#L35497).
Both use a reserved byte followed by a count byte and MHz words. This establishes
the existing parser's provenance, not the missing contents of the observed
30-byte reply. M2-004 adds local GPL diagnostics only; no donor source, different
layout, channel fallback or regulatory write is introduced. A developer-index
search yielded no relevant additional source; it is not evidence for a fix.

M2-004 observed exactly one surplus word beyond the declared channel count.
M2-005 follows the count-based behavior in
[Calico's pinned receiver](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/ar6k/ar6k_wmi.c#L77)
and the pinned Linux patch's `wmi_channelList_reply_rx` (78018–78029) and
`ar6000_channelList_rx` (46763 onward), retaining stricter bounds. The Calico
receiver was also retrieved at that commit through Firecrawl for this review.
Only compact length or one surplus word is accepted; its contents/meaning remain
unknown and it never becomes a channel. Linux `WMI_CMD_ERROR_EVENT` at 35748–35752
justifies the bounded command-ID/error-code diagnostics. No upstream file was
imported and no channel, power, security or regulatory override was added.
M2-005's hardware log now confirms that all 13 declared entries (2412–2472 MHz)
validate and scanning finds the configured network. It does not reveal the surplus
word or prove its purpose; that uncertainty remains unchanged. See the archived
[M2-005 result](../../tests/hardware/M2-005.result.json) for measured timings, public
identities and operator-reported AP/security setup.
The [M2-006 result](../../tests/hardware/M2-006.result.json) adds four scan logs with
matching identities and hashes. Two logs reach the existing 32-entry AP table;
local `bss()` in `source/radio/m2_wire.c` counts excess observations and preserves
the known target with bounded indexing. Existing `decoder_tests()` fixtures cover
the full-table path. The observed counts do not establish how many distinct APs
were excluded, nor do scan results establish security compatibility.


## M3 source and IP decision

**M3-SOURCE-001 / SOURCE_REVIEWED:** [M3-NETWORK](../M3-NETWORK.md) records
the pinned Calico host-supplicant/EAPOL boundary, NWM-specific WMI commands and
data/event layouts from the active Android3DS patch, license inventory, bounded
connection hypothesis and remaining security/entropy work. No additional donor
source is imported. The fixed connection tuple is not a hardware fact; no
authentication/cipher variant sweep is implemented. Generic Atheros field values
are not assumed compatible with the Nintendo firmware.

The selected stack is lwIP with NO_SYS=1/raw callbacks in one ARM11 application
context. Its [official upgrade documentation](https://www.nongnu.org/lwip/2_1_x/upgrading.html)
was read on 2026-10-08 and establishes dual IPv4/IPv6 capability, not a working
3DS port. IPv6 is a later extension; no lwIP snapshot or security implementation
is linked in M3-001. Pin/review the chosen snapshot before integration.


## M3 transmit/MIC and cryptographic provenance

**M3-SOURCE-002 / SOURCE_REVIEWED**, 2026-10-08. M3-001's five public logs now
establish the fixed connection tuple, association event and M1 receive layout on
the documented console/AP. They do not establish the outgoing data layout.
[M3-NETWORK](../M3-NETWORK.md) records the separate M3-002 TX/pstream hypothesis:
active functions `ar6000_data_tx`, `wmi_dix_2_dot3`, `wmi_data_hdr_add`,
`wmi_implicit_create_pstream`, and `wmi_create_pstream_cmd` in the
[pinned Linux patch](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/linux.diff).
Linux remains a GPL-2.0 protocol reference; no source/runtime is imported.
Calico's different 63-byte pstream and DSi BIOS crypto/RNG are not reused.

[hostap RSN supplicant at d945ddd368085f255e68328f2d3b020ceea359af](https://git.w1.fi/cgit/hostap/tree/src/rsn_supp/wpa.c?id=d945ddd368085f255e68328f2d3b020ceea359af)
(tag hostap_2_11) was retrieved/reviewed through Firecrawl. Its
`wpa_supplicant_send_2_of_4` and `wpa_supplicant_verify_eapol_key_mic` support the
RSN message-2 zero key length, MIC flags/calculation and verification order.
BSD-3-Clause reference, no source copied/linked. Local bounded state handling is
not presented as a complete hostap port or production supplicant.

Unmodified MbedTLS 3.6.5 SHA-1 and required headers were imported from
[the pinned Android3DS snapshot](https://github.com/Octoblimp/Android-Eclair-3DS/tree/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/third_party/telco_https/mbedtls-3.6.5).
All 15 file hashes are in libraries/mbedtls-sha1.upstream.json; original notices
are preserved. Apache-2.0 is the selected license from the upstream dual license,
compatible with this GPL-3.0-or-later application; licenses/mbedtls.txt contains
the notice. Only SHA-1 is enabled; local GPL HMAC/PRF/zeroize adapters are separate.
[RFC 2202](https://www.rfc-editor.org/rfc/rfc2202.txt) supplies HMAC-SHA1 test cases
1, 2 and 6. PTK/EAPOL expected frames are public synthetic fixtures independently
calculated with Python hashlib/hmac, never private captures.

Nonce provenance is the operator's Mac OS random source through Python secrets;
default passphrase derivation uses hashlib PBKDF2-HMAC-SHA1; M3-011 also supports
an explicit plaintext mode with on-console derivation. The 3DS PRNG's entropy quality
is not assumed. Private provisioning, one-use FAT marker limitations, erasure
boundaries and remaining key-installation work are specified in M3-NETWORK.md.


## M3 key-data, key ordering and lwIP provenance

**M3-SOURCE-003 / SOURCE_REVIEWED**, 2026-10-08. M3-002 physically passed M2 TX,
M3 MIC, nonce reservation and radio/SD cleanup; see the archived result. Its
163-byte M3 with 64 encrypted bytes does not reveal or validate key-data contents.

The pinned hostap `wpa_supplicant_process_3_of_4`, `wpa_supplicant_send_4_of_4`,
`wpa_supplicant_install_ptk` and key-data parsing/decrypt path were reviewed for
MIC-first unwrap, exact AP RSN/RSNXE binding, M4-before-key-install ordering and
no reinstallation on retries. The local bounded state machine is not a complete
hostap port. Source compatibility does not establish hardware key execution.

The pinned Linux patch's active `wmi_addKey_cmd`, `ar6k_cfg80211_add_key`,
`wmi_cmd_send`, `wmi_sync_point` and `wmi_dataSync_send` justify the new **hypothesis**:
51-byte ADD_CIPHER_KEY command, AES wire4, pair/group usage0/1, RSC/key/opctrl/MAC
layout, plus WMI sync command/BE data message before and after each key. Calico's
unfinished sync TODO is not reused. No Linux source was copied or linked.
M3-NETWORK.md records exact offsets, line locations and remaining uncertainty.

MbedTLS `library/aes.c`, `library/ctr.h` and `include/mbedtls/aes.h` were added
unmodified to the same pinned 3.6.5 subset, now **18 files**. SHA-1/AES-128 only,
ROM tables, no TLS/PSA/assembly; original notices and Apache-2.0 choice retained.
The local RFC3394 adapter is checked against
[RFC3394 section4.1](https://www.rfc-editor.org/rfc/rfc3394.txt) and independent
Python cryptography46.0.5 fixtures. This host-only optional fixture generator is
not a runtime or normal build dependency. Volatile erasure covers AES/auth
workspaces and WMI stack/mailbox copies after synchronous PIO return.

**lwIP 2.2.1** is pinned to
[77dcd25a72509eb83f72b033d219b1d40cd8eb95](https://github.com/lwip-tcpip/lwip/tree/77dcd25a72509eb83f72b033d219b1d40cd8eb95),
peeled from STABLE-2_2_1_RELEASE (tag object009c2256469004009488b3385ba269461e8eb616).
Reviewed [opt.h](https://github.com/lwip-tcpip/lwip/blob/77dcd25a72509eb83f72b033d219b1d40cd8eb95/src/include/lwip/opt.h),
[main-loop guidance](https://github.com/lwip-tcpip/lwip/blob/77dcd25a72509eb83f72b033d219b1d40cd8eb95/doc/doxygen/main_page.h),
Filelists.mk, DHCP/ACD, netif/Ethernet, timers and memory ownership in source.
196 unmodified files, exact hashes in libraries/lwip.upstream.json; BSD-3-Clause
notice retained in libraries/lwip/COPYING and licenses/lwip.txt. No upstream
scripts executed; normal builds use only vendored files. Local NO_SYS=1 port
uses fixed storage and raw callbacks, with TCP/IPv6/socket/netconn disabled for
the original finite DHCP probe. Test adapters stay host-only. M3-005 later passed
DHCP; the TCP extension is recorded below.

## M3 minimum-frame padding and safe failure diagnostics

**M3-SOURCE-004 / SOURCE_REVIEWED**, 2026-10-08. M3-003 received two IP/UDP
frames then rejected a 62-byte NWM body during DHCP. Length/SNAP fields were not
logged, so the cause is not established. No private capture was requested.

[RFC1042](https://www.rfc-editor.org/rfc/rfc1042.txt), Ethernet/MAC frame discussion,
documents minimum-frame padding outside protocol lengths. Ethernet's 64 bytes
including FCS correspond to 60 without FCS; adding the known NWM2 header gives
62. This motivates a bounded hypothesis, not an assertion that the failed frame
was ARP or had zero padding. The local parser permits only zeros at that minimum
extent and strips them before upper-layer parsing. No arbitrary surplus or FCS
interpretation is added.

The pinned [Android3DS Linux patch](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/linux.diff)
SHA-256 `e7d52cfb9d3284cd1c42294fafb80c8aa0d355ab94138ab995c3dba66782d43b`,
active `wmi_dot3_2_dix` at line76836 and RX calls at47997/48027, converts SNAP to
DIX without an exact wire-extent check. Linux GPL-2.0 protocol reference only;
no copied code. Existing Calico/NWM header and TX definitions remain unchanged.
The new regression is synthetic: ARP28 + SNAP8, 802.3 header14, padding10,
NWM2 =62. Added diagnostics export validation predicates/lengths/type only;
DHCP state before cleanup distinguishes CHECKING from final OFF.

## M3 protocol dispatch and observed DHCP progress

**M3-SOURCE-005 / SOURCE_REVIEWED**, 2026-10-08. M3-004 proved SNAP mismatch
with exact declared/available46, not padding. It did not capture the LLC/OUI
identity. The pinned [lwIP dhcp.c](https://github.com/lwip-tcpip/lwip/blob/77dcd25a72509eb83f72b033d219b1d40cd8eb95/src/core/ipv4/dhcp.c)
sets CHECKING in dhcp_check after ACK handling; its logged state8 establishes
that progress, not BOUND/readiness. No claim of a specific unknown protocol.

[RFC1042](https://www.rfc-editor.org/rfc/rfc1042.txt) identifies LLC's three
fields and SNAP's AA/AA/03 plus zero OUI for EtherType dispatch.
[RFC1122 section2.3.3](https://www.rfc-editor.org/rfc/rfc1122.txt) confirms that
encapsulation distinction and MTU1492 for 802.3. These are format references,
not evidence that the console supplied a particular unrelated protocol.
Pinned [lwIP ethernet_input](https://github.com/lwip-tcpip/lwip/blob/77dcd25a72509eb83f72b033d219b1d40cd8eb95/src/netif/ethernet.c)
counts unknown protocols, frees their packet and leaves the interface running.
The active pinned Linux RX path also drops unprocessable frames per packet;
no Linux code is imported. Local dispatch uses that ownership principle for
unsupported LLC/OUI after envelope bounds/padding validation. No such bytes
reach IP/auth, no protocol responses are added and no deadline is reset.

## M3 TCP service and sequence numbers

**M3-SOURCE-006 / SOURCE_REVIEWED**, 2026-10-08. M3-005's matching physical log
establishes DHCP BOUND/cleanup on the documented console/AP, not TCP stability.
The new diagnostic enables the already pinned lwIP2.2.1 sources without donor edits:

- [raw callback API/contracts](https://github.com/lwip-tcpip/lwip/blob/77dcd25a72509eb83f72b033d219b1d40cd8eb95/src/include/lwip/tcp.h):
  pbuf ownership, ERR_MEM refusal, sent callback counts acknowledged bytes,
  error callback runs after PCB free, and abort within callback requires ERR_ABRT.
- [TCP lifecycle and ISN hook](https://github.com/lwip-tcpip/lwip/blob/77dcd25a72509eb83f72b033d219b1d40cd8eb95/src/core/tcp.c):
  tcp_close transfers lifetime even when FIN allocation is deferred internally;
  no PCB dereference afterward. tcp_abort removes/purges active/TIME_WAIT state.
- [TCP input/FIN handling](https://github.com/lwip-tcpip/lwip/blob/77dcd25a72509eb83f72b033d219b1d40cd8eb95/src/core/tcp_in.c)
  and [private list declarations](https://github.com/lwip-tcpip/lwip/blob/77dcd25a72509eb83f72b033d219b1d40cd8eb95/src/include/lwip/priv/tcp_priv.h):
  LAST_ACK retirement and explicit cleanup of project-port half-open/closing
  PCBs. This local port depends on that pinned internal API; upgrades need review.
- [ISN and pool options](https://github.com/lwip-tcpip/lwip/blob/77dcd25a72509eb83f72b033d219b1d40cd8eb95/src/include/lwip/opt.h):
  LWIP_HOOK_TCP_ISN, NO_SYS/raw constraints, fixed send/receive and PCB/segment
  bounds. IPv6/socket/netconn stay disabled; TCP is now enabled.
- [RFC6528 section3](https://www.rfc-editor.org/rfc/rfc6528.txt): clock plus keyed
  connection tuple, private key changes per boot, and limitations against peers
  who observe traffic. The local design uses the existing reviewed HMAC-SHA1
  primitive, domain-separated from WPA PTK derivation, with PMK and an independently
  OS-generated reserved SNonce. A public clock/xorshift seed is not the key.

The codec, lwIP adapter, bounded deadline transition, Python client and host
adapters are original local GPL-3.0-or-later code. SHA-256/HMAC/AES donors and
notices are unchanged; no new Linux/security source was copied. No build or
extraction input is downloaded. Source inspection and synthetic packet tests
establish ownership/bounds logic, not target radio throughput or a ten-minute
hardware pass. The subsequent M3-006 short-traffic pass/ten-minute failure is
recorded in STATUS.md and tests/hardware/M3-006.result.json.

## M3 WPA2 group renewal

**M3-SOURCE-007 / SOURCE_REVIEWED**, 2026-10-08. Pinned hostap_2_11,
commit `d945ddd368085f255e68328f2d3b020ceea359af`, BSD-3-Clause reference:

- [supplicant group handshake](https://git.w1.fi/cgit/hostap/tree/src/rsn_supp/wpa.c?id=d945ddd368085f255e68328f2d3b020ceea359af):
  wpa_supplicant_process_1_of_2 requires an established initial exchange and
  encrypted GTK KDE; install before send_2_of_2. RSN response uses descriptor2,
  MIC/SECURE/version2 (0302), key length0 and copied replay. verify_mic runs before
  unwrap. install_gtk compares existing GTK material and avoids reinstallation;
  gtk_tx_bit_workaround ignores GTK Tx selection with a negotiated pairwise key.
- [authenticator group request](https://git.w1.fi/cgit/hostap/tree/src/ap/wpa_auth.c?id=d945ddd368085f255e68328f2d3b020ceea359af):
  REKEYNEGOTIATING emits GTK KDE24 for CCMP without PMF, zero RSN key length,
  current RSC, no required new nonce, MIC/ACK/SECURE/version2 plus encrypted
  data flag (1382). The sender increases replay for retransmissions; AES wrapping
  of24 bytes yields32. This agrees with M3-006's public metadata, but cannot
  establish that failed frame's MIC/authenticity.

The original local group handler uses the existing pinned MbedTLS SHA-1/AES
primitives and RFC3394 adapter. No hostap/Linux source is copied. Initial NWM
key/SYNC command layouts remain those already reviewed for M3-003 and observed
with usable DHCP/TCP in M3-005/006. M3-007 later passed two authenticated group
updates during its ten-minute physical traffic test on the documented setup.
Local bounded extensions accept byte-identical authenticated equal-counter
group duplicates and keep keyed fingerprints/slot bindings for the association's
initial plus15 new GTKs. Upstream normally drops equal/old counters; this local
duplicate-response policy never reinstalls a key or extends a deadline. Tests
exercise the difference explicitly, including retired and aliased key rejection.

## M3 bounded incorrect-key experiment

**M3-SOURCE-008 / SOURCE_REVIEWED**, 2026-10-08. No new donor code, register
values, timing guesses or command variants. The existing local m3_ptk/M2 MIC
path follows the pinned hostap/WPA2 references in M3-SOURCE-002, and the existing
private helper derives PMK using PBKDF2-HMAC-SHA1. M3-008 changes only a RAM copy
at that derived-key boundary after durable nonce reservation. This is explicitly
a negative experiment, not a new authentication implementation or a fake radio
response. Its correct-AP host fixture verifies that the actual resulting M2 MIC
does not match the independent correct-key vector. Existing native short deadlines
bound the real AP exchange; failure classification retains actual errors and
requires evidence that the exchange reached M2. A normal timeout does not by
itself identify a wrong password. M3-008 stopped on disconnect EVENT_FORMAT;
M3-009 passed the bounded-failure check after the source review below.

## M3 disconnect event extent

**M3-SOURCE-009 / SOURCE_REVIEWED**, 2026-10-08. The pinned Android3DS
[packed WMI_DISCONNECT_EVENT](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/linux.diff#L35687)
contains status:u16, BSSID[6], reason:u8, assocRespLen:u8, assocInfo[1]: ten
fixed bytes plus a one-byte array placeholder. The active
[NWM receiver](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/linux.diff#L77515)
checks assocRespLen against len minus ten before passing that tail onward;
its compact form has BSSID[6], reason and two reserved bytes. Local compact
7/9-byte acceptance is unchanged. Source file SHA-256:
`e7d52cfb9d3284cd1c42294fafb80c8aa0d355ab94138ab995c3dba66782d43b`.
These are protocol/layout observations, not newly imported GPL-2.0 source.

The old local full-event equality check rejected a zero-length tail with the
struct's placeholder still present. M3-009 permits declared length through
declared length plus one, as the existing CONNECT decoder does; this is tighter
than the donor's lower-bound-only check. It reads no tail bytes, allocates
nothing, and does not widen any hardware profile or command sequence.

M3-008 proves only event1003/body11 and four M1/M2 attempts, not the missing
assocRespLen or AP reason. A declared-zero/one-available event is therefore a
source-based explanation, not an observed capture. Host tests use synthetic
identities/status/reason and reproduce the old rejection. The next native log
records layout and declared/available lengths before validation, resets stale
reason/status, and publishes those fields only after a valid extent. Private
BSSID, association contents and placeholder bytes are never logged.

M3-009 subsequently supplied HARDWARE_PASS: full11, declared0/available1,
reason4/status2 after four incorrect-key M1/M2 attempts. This confirms that the
bounded placeholder case occurs on the documented console/profile/AP. It does
not recover M3-008's missing bytes or make the event a general password detector.

## M3 unavailable-network experiment

**M3-SOURCE-010 / SOURCE_REVIEWED**, 2026-10-08. No new imported code, register
values, protocol fields or command variants. Existing `m2_radio.c` scan sends
the previously reviewed passive scan tuple over the firmware's allowed-channel
list, waits at most12s, then distinguishes NO_NETWORKS, AP_UNCONFIGURED and
AP_NOT_FOUND. Its enclosing45s deadline and M1 cancellation/reset remain intact.
The source pins/provenance for this path remain those in M2-RADIO.md.

The dedicated test supplies a different, non-secret32-byte RAM comparison name
to that actual scan and observes the original configured network separately
through `m3_observe_scan`. The test name is not a key/nonce/entropy source and
the scan does not submit a probe SSID. Seeing the original compatible AP is
required so failed RF reception cannot pass as absence. An unexpected match to
the test name prevents a pass and still cannot reach association. No actual
scan event or result is filtered out, replaced or manufactured by the payload.
The state after discovery is tested; physical AP removal and post-association
IP/session invalidation remain separate hardware evidence.


## M3-011 passphrase derivation and diagnostic restoration

The local fixed WPA2 PBKDF2 loop was reviewed against
[MbedTLS 3.6.5 pkcs5_pbkdf2_hmac](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/third_party/telco_https/mbedtls-3.6.5/library/pkcs5.c#L268):
U1=HMAC(password, SSID || big-endian block index), then4095 further HMACs and
XOR accumulation, two blocks truncated to32 bytes. That reference file's
SHA-256 is1d29edc77054f108a204b7358eb039dbc506ed485871708dc35857d7836eee07.
No pkcs5/MD/TLS runtime or new upstream source was imported. The existing
HMAC/SHA-1 implementation remains the primitive. HOST_TESTED evidence includes
the published password/IEEE WPA2 vector and independent Python hashlib results
for minimum/maximum passphrase/SSID lengths, binary SSID bytes and spaces,
as well as bounded cancellation/timeout and output erasure tests.

MbedTLS and TinyCrypt file hashes remain identical to their imported manifests.
The user explicitly chose raw stack diagnostics plus a sensitivity warning
instead of moving crypto scratch or patching these components. PMK bytes are
copied to the HMAC stack pad (its XORed form is also recoverable); the credential
hash and AES/SHA routines have stack intermediates. With plaintext input, the
passphrase likewise reaches HMAC work buffers. No raw dump is a sanitized log.

The libn3ds fatal-path restoration is based on the same
[pinned debug.c](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/source/arm11/debug.c).
Assembly exception entry/register capture remains unchanged. Locally, ARM9
PREPARE_POWER is queued behind an active operation, avoiding ISR filesystem
reentry; a bounded polled response keeps the screen/keypress usable if the peer
cannot finish. The cumulative vendor patch records these C changes. Timing,
exception-screen layout and actual failed-peer/power-off behavior still need
hardware evidence; source review and fake-clock tests cannot establish them.


## M3-014 on-device entropy (SOURCE_REVIEWED)

[GBATEK PRNG/OTP register documentation](https://problemkaputt.de/gbatek-3ds-crypto-prng-and-otp-registers.htm)
describes 32-bit changing reads at 0x10011000 and 0x10011010, a constant random
value at 0x10011020, and use as a generator seed source. Only the two changing
registers are selected. [3dbrew IO registers](https://www.3dbrew.org/wiki/IO_Registers)
identifies ARM9 PRNG use by Boot9/Process9. These reverse-engineering references
do not establish an entropy rate or cryptographic guarantee.

Pinned libn3ds ccbb6a94d60bea2e6a1901263251636b192bad3f already supplies
[PRNG register layout](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/include/drivers/prng.h),
[32-bit ARM9 readers](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/source/arm9/drivers/prng.c)
and [IPC dispatch](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/source/arm9/ipc_handler.c).
Current local bounded PXI/main-loop ownership is reused. No new upstream patch,
register write, PRNG seed-register read, OTP/fuse access or NAND access.

The same pinned MbedTLS 3.6.5 snapshot supplies unmodified
[ctr_drbg.c](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/third_party/telco_https/mbedtls-3.6.5/library/ctr_drbg.c),
ctr_drbg.h and prerequisite entropy.h/md.h declarations. All 22 vendored files
have individual hashes in libraries/mbedtls-sha1.upstream.json, Apache-2.0
license choice retained. The generic entropy module is not compiled: the local
callback supplies SHA-256-conditioned native samples. AES-128 CTR_DRBG known-answer
self-tests (prediction resistance on/off) run only in host tests. No TLS, PSA,
OS RNG, library modifications or dynamically allocated generator state.

Exact entropy architecture, timing, ownership and limitations are recorded in
ARCHITECTURE.md. M3-014 is the first native hardware check, not proof of measured
entropy quality. Old host-pool documentation below/above describes issued
M3-002–013 behavior; the current native path never consumes that pool.


M3-014 hardware update (2026-10-09): **HARDWARE_PASS**, one reported cold launch
using device entropy/passphrase mode, WPA2/DHCP/three pings, one GTK renewal and
clean local shutdown. 64 samples collected in 1.115 ms, no host nonce reserved.
See [result](../../tests/hardware/M3-014.result.json). This supersedes the earlier
HARDWARE_PENDING status for this path, without establishing an entropy rate,
lane independence or a cross-boot statistical claim. M3 is covered across
recorded revisions; M4 FTP and later reconnect/active-transfer recovery remain.

## M4 protocol and platform review

SOURCE_REVIEWED: [RFC 959](https://www.rfc-editor.org/rfc/rfc959.html) commands,
control/data lifetime, transfer replies and ABOR;
[RFC 2428](https://www.rfc-editor.org/rfc/rfc2428.html) EPSV IPv4 reply;
[RFC 3659 section 4](https://www.rfc-editor.org/rfc/rfc3659.html#section-4) exact
TYPE-dependent SIZE and FEAT advertisement. Local implementation supports the
subset documented in M4-FTP.md, not complete FTP conformance.

[ftpd session source](https://github.com/mtheall/ftpd/blob/ac23689a0e65a7b8b7015fbeda380be36070a4f9/source/ftpSession.cpp),
GPL-3.0, reviewed for path/session/passive/ABOR organization. No code imported;
its POSIX/C++ backend is not linked. Local state machine uses existing pinned
lwIP raw callbacks. No new third-party runtime dependency.

[libn3ds ARM9 startup](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/source/arm9/start.s)
MPU FCRAM region and corresponding ARM11 MMU/mem_map checked for the bounded
0x20000000–0x20200000 arena. Native cold use/cache coherence is hardware pending.
Local changes reserve that region from the existing allocator and explicitly zero
it before use. PXI response cache acquisition preserves the donor protocol;
async polling and handle-membership fixes are local changes, inventoried in
patches/libn3ds-changes.json and libn3ds-m0.patch (historical filename).

## Linked upstream supplicant (M4-002, supersedes reference-only notes)

SOURCE_REVIEWED: [hostap 9c6ac75f731cf64f7b91af95325caa1a49f9676e](https://git.w1.fi/cgit/hostap/commit/?id=9c6ac75f731cf64f7b91af95325caa1a49f9676e),
BSD-3-Clause. Imported RSN supplicant/common/crypto/utils sources are inventoried
in `libraries/wpa_supplicant.upstream.json`; header-only socket include exclusion
in `patches/wpa_supplicant-native-includes.patch`; exact os_memcmp_const/os_memdup
extractions retain origin/license. No upstream algorithm edits. Host provenance
tests verify every imported file and the precise local header change. See
[port](../WPA-SUPPLICANT.md) for state/driver ownership and evidence limits.

Upstream `wpa_supplicant/wpa_supplicant.conf` describes WPA3 SAE and mandatory PMF.
This is upstream software support, not proof of NWM management-frame/key support.
The native profile remains explicit WPA2/CCMP. Legacy WEP/TKIP mappings and future
SAE/PMF capabilities must be established before adding native configuration modes.

## M4-003 full-frame bound provenance

SOURCE_REVIEWED against [Android3DS3227b806deb5bd1a3ba1a03fb4fc94a5bab23162
linux.diff](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/linux.diff):
`WMI_MAX_NORMAL_RX_DATA_FRAME_LENGTH` and `WMI_MAX_TX_DATA_FRAME_LENGTH`
(lines39217–39220 in the pinned local patch) specify1500 plus WMI/MAC/SNAP;
`wmi_dix_2_dot3` (around76464) adds SNAP to the declared Ethernet payload length.
The active N3DS receive bounds around47835–47886 check declared length against
available bytes. Patch SHA-256 remains
e7d52cfb9d3284cd1c42294fafb80c8aa0d355ab94138ab995c3dba66782d43b.
Combined with the already established NWM header2, MAC14 and SNAP8, this gives
1524, not1516. Existing code was too strict. This establishes a supported bound,
not the unrecorded contents of M4-002's failed packet. All adaptation is local;
no Linux source is copied. Calico's MAC/SNAP-to-DIX conversion is consistent but
its weaker header validation was not adopted.

M4-004 operational SDIO clock: [Calico SDIO CIS/rate selection](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/sdio.c#L162),
[Calico clock-write ordering](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/tmio.c#L351),
[Calico speed decoding](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/tmio.c#L555), and
[libn3ds native clock/dividers](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/include/drivers/tmio.h#L174).
Reviewed the pinned local sources. The selected /16 is within the runtime CIS
limit, not an assumption that DSi timing applies to native 3DS. Local bounded
transition retains one-bit PIO; source review/host mocks do not validate electrical
operation. Existing Calico ZPL-2.1 attribution applies; no new source component.

M4-005 four-bit source review: [pinned Calico SDIO capability, interface and E4MI handling](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/sdio.c#L178)
and [pinned native libn3ds width bit](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/include/drivers/tmio.h#L201).
The pinned Android3DS linux.diff around line11873 advertises MMC_CAP_4_BIT_DATA
for the AR6014 controller. These sources support the implementation hypothesis;
only a new physical run establishes this payload's four-bit data integrity.
No new third-party component is imported; Calico algorithm attribution is retained.

## Font compatibility review

The donor font's 2560 glyph bytes in the recorded deletion patch exactly match
upstream [Linux font_6x10.c](https://raw.githubusercontent.com/torvalds/linux/master/lib/fonts/font_6x10.c)
as retrieved for this review. The upstream file bears SPDX GPL-2.0, while core
libn3ds files explicitly grant GPL version 3 or later. The
[FSF compatibility guidance](https://www.gnu.org/licenses/gpl-faq.html#v2v3Compatibility)
says GPLv2-only and GPLv3 are incompatible; GPLv2-or-later can use GPLv3.
That compatibility rule alone does not establish a conflict for the glyph data:
it first requires copyrightable material. The U.S. Copyright Office's
[digitized-typeface policy](https://cdn.loc.gov/copyright/history/mls/ML-393.pdf)
excludes data that merely depicts a typeface, including bitmap representations.
Its current [Compendium section 723](https://www.copyright.gov/comp3/chap700/ch700-literary-works.pdf)
distinguishes uncopyrightable typeface designs from font-generating programs
containing sufficient original code. The earlier inference of an apparent
conflict from the SPDX labels alone was therefore too strong. For raw typeface
bitmap data, those U.S. rules support reuse without relying on the GPL grant;
this is an application of the guidance, not a legal determination covering
every symbol in this particular sheet or distribution in other jurisdictions.
No violation by libn3ds has been established. Changing firmftp's own notice still
cannot relicense its incorporated GPLv3-only-or-later program dependencies down
to GPLv2.

Historical bundles retained the original font in a deletion patch. M4-006 instead
restores the unmodified upstream header as an unused source file and includes
Proggy Tiny in the target. Existing immutable bundles are not rewritten.

M4-007 restores the default libn3ds font include at the operator's request,
removes the Proggy override and retains upstream source notices unchanged.

M4-007 packaging excludes Finder `.DS_Store` metadata from build/source inputs;
these machine-local binary files are not project sources. No metadata is deleted.


## M5 upload storage review

M5-SOURCE-001 / SOURCE_REVIEWED. The pinned
[FatFs f_rename implementation](https://github.com/WonderfulToolchain/wf-fatfs/blob/1cb54bc00235c93b33c76b0de4267bc10015562d/source/ff.c)
checks destination lookup and returns FR_EXIST for an existing different object;
it creates the new entry, removes the old entry, then calls sync_fs. Errors can
occur after metadata changes, so local FTP cleanup never unlinks either name
after a failed publication. FA_CREATE_NEW rejects existing temporary files.
f_write reports its actual byte count; short successful writes are treated as
failure. Explicit f_sync and checked f_close precede publication. Native fClose
releases the handle bitmap even on failure; uploads never publish after that error.
FF_FS_LOCK remains 0; one ARM9 owner serializes all operations. Temporary names
are reserved at every public path boundary, and final files are immutable to FTP.
This source review supports the no-replace/ordering contract, not a power-loss
atomicity or physical SD write-integrity claim. All algorithms are local code;
no new third-party runtime or license dependency is added.


M5-002 / SOURCE_REVIEWED: single-file parsing, local migration and native input
plumbing are original project code. Existing upstream PBKDF2/crypto and device
entropy remain unchanged. The legacy auth-file validator still gates PMK import;
no nonce material is imported into the active configuration. No new dependency.

## M6 source review

The pinned vendored lwIP core/tcp.c tcp_fasttmr and tcp_process_refused_data,
core/tcp_in.c refused_data handling, and priv/tcp_priv.h TCP_FAST_INTERVAL
establish retry-on-input/250ms-timer behavior. No upstream code change is needed.
The new FTP ring prevents ordinary receive-window bursts from hitting that path;
a failed-before/passed-after host regression establishes the scheduling issue.
The existing libn3ds PXI_pollCmd checks an independent 5-second response deadline
and enters terminal panic on timeout; recovery never reuses unresolved requests.
Full radio reset/rebootstrap after link loss remains a hardware hypothesis until
the M6-001 operator result. Dependencies and licenses are unchanged.


### M6-004 live-radio recovery — SOURCE_REVIEWED / HARDWARE_PENDING

Pinned [Android-Eclair-3DS linux.diff](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/linux.diff)
contains the Type4 WMI command enum, WMI_DELETE_CIPHER_KEY_CMD, and
wmi_deleteKey_cmd: disconnect=3, delete-key=0x17 with one-byte index. Ordinary
WMI_MAX_KEY_INDEX is 3 (the separate WAPI build override is not this WPA2 profile).
The donor sends both disconnect and key delete with NO_SYNC_WMIFLAG. Channel
command 0x11 uses reserved1, scanParam, phyMode, numChannels, then little-endian
u16 frequencies; WMI_11G_MODE=2. We restore only the previously obtained firmware
allowed-channel list, never a broader region or transmit-power setting. Existing
passive scan framing/dwell and association mode are reused.

These are operational volatile-state commands, with no EEPROM/NVRAM/board writes.
FIFO WMI submission orders deletes before the new scan/connect. Responses/credit
reports are consumed and old data discarded during recovery; unknown data
endpoints and malformed framing fail. The firmware's behavior across this exact
native live recovery remains a bounded hardware experiment, not a proven fact.
One reviewed full-reset fallback covers transport timeouts. All upstream pins,
licenses and the existing cold-bootstrap profile remain unchanged.


### M6-LOG-001 logging sources and local changes

Logger/filter/queue/file state machine and top-screen adapter are original project
code. The pinned libn3ds consoleInit(GFX_LCD_TOP), consoleSelect and existing Linux
font are reused without console-driver changes; GFX_flushBuffers publishes screen
writes. Existing PXI_beginCmd/PXI_pollCmd and ARM9 FatFs wrappers serialize log and
FTP requests with their existing cache-maintenance/deadline behavior. FS_MAX_FILES
is now 33 and the native file bitmap is u64 to support a logger plus 32 FTP files;
local changes are reflected in patches/libn3ds-m0.patch. The actual handle layer
is tested with all 33 slots, holes/reuse, full refusal and shutdown. Directory
limits remain unchanged. No new third-party library or license dependency.


M6-LOG-002 adds a local change to the same pinned libn3ds
`source/arm11/console.c`: bypass the deferred wrap for LF/CR, preserving one LF
advance at a full row and one for CRLF. The patch is in `libn3ds-m0.patch` and the
change inventory; upstream attribution remains intact. A host regression extracts
and executes the actual character routine with framebuffer/row stubs. The new
byte-ring/file FIFO/stream formatter glue is project code. libc provides formatted
streaming (newlib fopencookie on target, platform equivalent on host), with no new
vendored formatting implementation. FCRAM uses the existing allocator whose pool
excludes the reserved networking arena.

### M6-LOG-003 input routing (SOURCE_REVIEWED)

The pinned libn3ds `include/arm11/drivers/mcu_regmap.h` defines HOME_PRESS
(after 40 ms) and HOME_RELEASE. `source/arm11/drivers/mcu.c` enables these in
its default IRQ mask; `MCU_getIrqs(mask)` preserves cached events outside the
requested mask. The existing startup initializes MCU before main. Main consumes
only HOME events, without calling full HID initialization or changing IRQ ownership.
The actual button-routing function is host-tested with fake MCU events, real
header constants and the real diagnostic debounce routine. Physical HOME input
and graceful exit on this revision remain HARDWARE_PENDING.

M6-LOG-004 target ABI check: compiling a `_Static_assert(sizeof(LogLevel)==1)`
with the pinned devkitARM compiler and ARM11 architecture flags succeeded. The
previous logger's manual-visible assertion fails under host `-fshort-enums`.
Both portable and actual native-viewer regression suites now run with that flag
in addition to normal host enum sizing. The metadata fix is original project code.

## Persistent connection policy (M6-PERSIST-001)

SOURCE_REVIEWED: this is a local application policy change over the already pinned
SDIO/HTC/WMI, wpa_supplicant and lwIP ports. It introduces no hardware register
values, firmware profiles, regulatory changes or new upstream dependencies.
Individual command, scan, authentication and DHCP deadlines remain; validated
service handoff now permits a zero lifetime (persistent service). Recovery
classifies existing error enums rather than weakening authentication or protocol
validation. Host fake-clock evidence establishes software wrap/retry behavior,
not indefinite physical hardware reliability. See M6-RELIABILITY and the current
hardware request for that distinction.

## User-facing logging policy (M6-LOG-007)

Local application change only: explicit level policy and a bounded metadata queue
in the existing FTP state machine. No new dependency or hardware protocol/register
value. File completion events use the existing acknowledged/download and
synchronized/closed/published upload boundaries. The radio-state placement change
uses the already mapped FCRAM arena and its existing startup zero/cache clean;
it does not introduce DMA or change storage/controller ownership.

### SD root metadata (M6-ROOT-001)

The pinned libn3ds FatFs already implements `FF_WF_STAT_ORIGIN_DIRECTORY` in
`libraries/fatfs/source/ff.c`, f_stat's NS_NONAME branch. Enable that existing
option in `source/arm9/fatfs/ffconf.h` (recorded in libn3ds-m0.patch); it returns
AM_DIR for sdmc:/ without changing disk contents or the filesystem algorithm.
The actual FatFs host RAM-disk test covers root stat/list and demonstrates that
f_stat through an SFN can return the SFN while readdir returns the long name.
Native root validation accounts for this. HOST_TESTED is not a hardware pass.
