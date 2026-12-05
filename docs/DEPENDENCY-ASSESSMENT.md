# Dependency assessment

Assessment: 2026-12-02, against the pins in [Dependencies](DEPENDENCIES.md).
The lwIP, FatFs and supplicant updates have the scoped hardware coverage below.
The subsequent migration to [TF-PSA-Crypto 1.3.0](CRYPTO.md) replaces Mbed TLS
3.6.8 and has a scoped debug cold-start/rekey/download `HARDWARE_PASS`. Migration
validation is complete at that scope; controlled recovery and release-specific
hardware checks were not repeated. Earlier crypto-provider smoke tests do not
establish additional native behavior for the new provider. This is a selected-source and
integration review, not a complete security audit.

## Findings and priorities

| Component | Finding | Next action |
| --- | --- | --- |
| TinyCrypt (retired) | Upstream ended maintenance. SHA-256 callers now use TF-PSA-Crypto; TinyCrypt is no longer linked. | No outstanding TinyCrypt migration. Existing immutable bundles retain their original sources/notices. |
| TF-PSA-Crypto | Migrated from Mbed TLS 3.6.8 to 1.3.0 using public PSA adapters, bounded volatile keys and CPU-owned generators. | See [crypto ownership and checks](CRYPTO.md); migration validation is complete with host tests, both native builds and scoped debug hardware checks; retain the documented coverage limits. |
| lwIP | Updated to the reviewed 2.2.2-dev snapshot, including security and ordinary fixes. Configuration and selected files are unchanged. | Host/native checks and a scoped release smoke cover integration. Preserve retained-query cleanup and the IPv4 statistics correction; the later supplicant debug/release smokes cover short AP recovery, but not DHCP lease renewal. |
| wpa_supplicant | The entire existing source selection now uses the reviewed forward development snapshot, including PTK-buffer forced erasure. Feature selection and native adapters are unchanged. | Host/native checks and New 3DS XL debug/release smokes cover cold saved-NAND WPA2 startup, short-outage recovery and verified downloads; debug also checked group-key renewal. Subsequent saved-profile checks on this pin cover WPA1/AES and WEP-128/DHCP/fallback; WPA1/TKIP and legacy rekey have not been retested on it. |
| libn3ds | The only later upstream change is optional QTMRAM support. Its changed files preprocess identically with our feature selection. | Keep the platform pin; no applicable fix found in this delta. |
| FatFs | The fork remains at R0.16 patch 1. Official patch 2 and the corrected validation order for cached cluster shifts are now integrated. The old failures reproduce on host fakes. | Preserve the permanent malformed-geometry regressions and existing fork optimizations. No full tree replacement is needed for these fixes. |
| Toolchain / CI | Both jobs select `ubuntu-26.04`. Host tests use runner Clang 21; native builds use the digest-pinned devkitPro image and build both FIRM helpers from pinned submodules. Both variants are packaged without repeating builds/tests. | Preserve the [documented environment split](TESTING.md#reproducible-build), formatter checksum and Python 3.9 floor. Local `3dsfirmdev` remains a convenience image; its host helpers need not be byte-identical to freshly built CI tools. |

TinyCrypt's maintenance statement is in its
[pinned README](https://github.com/intel/tinycrypt/blob/cf24c907a61c01bc2c4e1ee0ae24457c27a840a2/README).
Mbed TLS's [3.6.8 release notes](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.8)
give 28 March 2027 as the 3.6 support endpoint and recommend TF-PSA-Crypto for
crypto-only consumers. The provider migration is implemented; native hardware validation remains
separate from source, host and build checks.

## Advisory applicability checks

### lwIP mDNS search overflow

The [upstream fix](https://github.com/lwip-tcpip/lwip/commit/ab2f69c7d8980c01cdd67ed4b23ac61118ed0205)
bounds a failed PTR/SRV name copy in `mdns_handle_response` (CVE-2026-112062).
The updated source includes this fix and the subsequent short-SRV check.
`include/lwipopts.h` also keeps `LWIP_MDNS_SEARCH` at zero, excluding the search
path from the native build. `LWIP_MDNS_RESPONDER` is enabled: disabling
search does **not** exclude all mDNS response parsing or prove the responder safe.
Enabling service search would still require dedicated coverage.

The [MQTT advisory](https://www.cisa.gov/news-events/ics-advisories/icsa-26-265-01)
and [SMTP advisory](https://www.cisa.gov/news-events/ics-advisories/icsa-26-279-02)
concern upstream applications not selected into this build. Do not describe all
upstream apps as disabled: mDNS is selected and patched. The root dependency
inventory now reflects that distinction. The selected-source comparison below
also includes fixes without CVE identifiers.

### Supplicant PMKSA context validation

The [upstream advisory](https://w1.fi/security/2026-2/missing-network-context-validation-for-pmksa-caching.txt)
requires the selected cache entry to match network context and key management.
In the pinned `src/rsn_supp/wpa.c`, `wpa_supplicant_get_pmk()` already passes
`sm->network_ctx` and `sm->key_mgmt` to `pmksa_cache_get()`. Independently,
`source/security/wifi_auth.c` sets `disable_pmksa_caching = true`, creates a
supplicant for an authentication owner, and deinitializes it on cleanup. This
supports a source-level finding that the reported missing-check path is fixed;
it is not a new over-the-air security test.

The [multi-link advisory](https://w1.fi/security/2026-1/missing-ml-parsing-validation.txt)
also warns about station paths, so absence of `CONFIG_IEEE80211BE` alone would not
be a sufficient exclusion. firmftp selects the RSN state machine and helpers,
not the upstream station scan/BSS/ML-event or AP implementation identified there.
Reassess the advisory if importing those modules. Current feature selection also
omits SAE, mesh, RADIUS, enterprise EAP, WPS and P2P; the
[upstream advisory index](https://w1.fi/security/) remains the starting point for
future reviews. Release ancestry was subsequently checked using the complete
isolated upstream graph; see the comparison below.

### Crypto feature selection and timing

[TF-PSA-Crypto configuration](CRYPTO.md) enables PSA hashing/AES and the required
RNG infrastructure. That original migration had no TLS, X.509, persistent keys, PKCS private-key parsing,
elliptic curves or post-quantum algorithms. Both CPUs now initialize a generator;
ARM9 uses HMAC_DRBG with SHA-256. PSA advisory applicability must be reviewed
against this new configuration, not inferred from the old direct-primitive build.

`MBEDTLS_AES_ROM_TABLES` **is** enabled. The
[AES ROM-table advisory](https://mbed-tls.readthedocs.io/en/latest/security-advisories/mbedtls-security-advisory-2026-11-aes-rom-tables/)
describes timing leakage through flash reads and says RAM execution can have
other timing side channels. firmftp loads code into AXI RAM and read-only
constants into DSP RAM (`arm11/arm11.ld`); the verified release map places the
AES S-box in DSP RAM. The advisory's flash-read mechanism therefore does not
match this layout. This is not a constant-time guarantee: neither cache-timing
resistance nor practical key recovery was measured. Merely disabling ROM tables
or upgrading the version would not establish either claim.

## Selected-source comparison

The initial comparison used isolated upstream copies. lwIP was compared from
`77dcd25a72509eb83f72b033d219b1d40cd8eb95` to
[`a33328d0ee94ad4d4656dcf80cc60b83cba941e2`](https://github.com/lwip-tcpip/lwip/commit/a33328d0ee94ad4d4656dcf80cc60b83cba941e2)
(2026-11-26); 24 inventory files differ. This is a development snapshot identifying
itself as 2.2.2-dev, not a newer stable release.

### lwIP: incorporated fixes

The full snapshot update includes every change below, rather than carrying a
backport series. The table records applicability and regression coverage; it does not list
missing patches. Permanent host regressions now cover
empty/data-bearing out-of-window handshake ACKs and sequence wraparound, every
short ARP/IPv4 header length, external DHCP ownership, and changed/same-address
renewal with ACD. Existing mDNS tests retain pending-query/timer teardown coverage.

| Upstream change | Applicability and regression coverage |
| --- | --- |
| [SYN_RCVD sequence validation](https://github.com/lwip-tcpip/lwip/commit/6a3a9442077b05e961e6ab42e599255d0c98af8d) | **Confirmed host behavior:** using actual FTP/lwIP and static IPv4, a correct ACK number with a sequence beyond the receive window triggered FTP acceptance on the previous pin. Substituting upstream `tcp_in.c` leaves the PCB in SYN_RCVD with no FTP connection event; a subsequent valid ACK succeeds. Permanent tests cover zero-length/data-bearing and wraparound cases. This is premature connection acceptance, not demonstrated FTP authentication bypass. |
| [TCP option-byte bound](https://github.com/lwip-tcpip/lwip/commit/3d896ba0a37ff3ce73270ca5e230707fe47f60e3) | Enabled parser can read a missing option-length byte. Test a final non-EOL/non-NOP kind without its length, including split headers and valid controls. |
| [Short ARP header](https://github.com/lwip-tcpip/lwip/commit/dc08cf7e71442858368fd5d87044a6e1e925a16b) | The receive adapter delegates ARP body validation to lwIP. Tests cover all short lengths and a valid ARP control through the actual adapter. |
| [Short IPv4 header](https://github.com/lwip-tcpip/lwip/commit/d5523bbfd1c4c3aacf6b78888a133d301120fada) and [UDP header before DHCP dispatch](https://github.com/lwip-tcpip/lwip/commit/102f8ffb151e146c609d4f315dc78c587cb7ad66) | Both enabled paths now have upstream checks. Tests cover every short IPv4 header length; dedicated short UDP/DHCP dispatch coverage remains useful. A local patch corrects the new IPv4 check from `IP6_STATS_INC` to `IP_STATS_INC` so IPv4 counters record rejection. |
| [DHCP renewal address and ACD](https://github.com/lwip-tcpip/lwip/commit/01e9026a0b7262ab60d2e2f37df9df8ecca68197) | Tests confirm that a renewal ACK changing the address performs ACD on the new address before readiness, while same-address renewal stays bound. No claim of a reproduced hardware failure. |

`net_ip_input()` accepts Ethernet frames up to 1514 bytes into a 1536-byte
`PBUF_POOL` allocation. NWM conversion validates the envelope and EtherType, not
ARP/IP/TCP internals. Thus the short-packet paths remain reachable, but reads past
packet length can remain inside allocated pool storage: the upstream heap-overflow
demonstration is not automatically a native crash or an ASan-detectable overflow
here. Test rejection/state/counter behavior as well as exact-sized host buffers.

The update also includes these defensive DHCP fixes:

- [Preserve external-memory ownership](https://github.com/lwip-tcpip/lwip/commit/31d8988f89699aa357b0468a700483ea340e9da9)
  together with [initial flag clearing](https://github.com/lwip-tcpip/lwip/commit/4599f551dead9eac233b91c0b9ee5879f5d0620a).
  We supply a static `struct dhcp`; current teardown uses
  `dhcp_release_and_stop()` and removes the interface without `dhcp_cleanup()`,
  so the incorrect-free path is not currently taken. Preserve that distinction
  while testing both external and internally allocated clients.
- [DHCP option traversal across pbufs](https://github.com/lwip-tcpip/lwip/commit/73b45e264293d5aa441fdc3e29f8a598ccfc6499).
  Current PBUF_RAW allocation fits each native frame in one pool element and IP
  reassembly is disabled. The multi-pbuf trigger is not reachable through this
  receive path; a chained-pbuf regression remains useful before changing receive allocation.

### lwIP: other differences

These changes are included too. Disabled features remain disabled. The upstream
`sys_check_timeouts()` return value is intentionally ignored by our application,
which already controls its polling cadence. Our mDNS patch now contains only
retained truncated-question cleanup; timer cancellation is upstream.

| Changes in the selected files | Disposition |
| --- | --- |
| mDNS removal timers (`07de8c51`) | Upstream now cancels the timers; the reduced local patch frees retained truncated-question chains. |
| mDNS search copy/SRV checks (`ab2f69c7`, `3a3182b0`) | Both are incorporated inside disabled service-search code. Enabling search still requires feature-specific tests. |
| TCP FIN-copy and out-of-window queue fixes (`777e6d40`, `3b94c1ab`) | Both require `TCP_QUEUE_OOSEQ`, which is zero. |
| AutoIP, IPv4 fragmentation/reassembly, IPv6 fragmentation, UDP-Lite, TCP timestamps, stats display | Relevant fixes are in disabled features. The timestamp change also targets big-endian behavior; native CPUs use little-endian. |
| `netif_find` short name, hardware-address bound, ARP condition ordering | No project call to `netif_find`; hardware address length is fixed at six. Useful defensive changes, lower priority than packet-input fixes. ARP ordering preserves normal behavior. |
| `pbuf_fill_chksum` arithmetic | Fix targets 16-bit integer promotion; native and host integers are 32-bit. |
| Small TCP packets use zero IP ID | Included wire behavior change: small packets now use zero IP ID. |
| `sys_check_timeouts` return type | API changes from void to a sleep interval; current callers intentionally ignore the return value. |
| HTTP/MQTT headers, documentation, release identifiers | Selected headers changed, but those applications are not built. No reason to import their features. |

### TF-PSA-Crypto migration

The selected backend is official 1.3.0 at
[`1161f3fc92b07e4d9f88a80ea735891de20308a7`](https://github.com/Mbed-TLS/TF-PSA-Crypto/tree/1161f3fc92b07e4d9f88a80ea735891de20308a7).
Its [migration guide](https://github.com/Mbed-TLS/TF-PSA-Crypto/blob/tf-psa-crypto-1.3.0/docs/1.0-migration-guide.md)
removes public direct SHA/AES/DRBG APIs. The owned digest and supplicant adapters
now use PSA hashes, volatile AES handles and the shared generator. No handshake
or cryptographic primitive is reimplemented. SHA-256 wire/file results remain
unchanged. TinyCrypt and Mbed TLS are no longer selected or linked.

The integration uses bounded native entropy, fixed RAM-only key slots and no
persistent key backend. ARM9 hashes still use inline contexts, but initialization
now also requires entropy and an HMAC_DRBG. ARM11 preserves in-place AES callers
through a disjoint temporary block, and session cleanup does not reset its shared
CTR_DRBG. The [crypto guide](CRYPTO.md) records ownership, failure handling,
selected/generated source provenance and validation scope. Upstream generated
glue is reproduced from the pinned framework, not edited manually.

Existing independent SHA-256, SAVE/NWM/radio/stream and supplicant fixtures remain
the primary compatibility checks. Added tests exercise initialization failure,
key-slot exhaustion/reuse and the native IPC busy boundary. The completed debug
hardware check covers cold NAND reads, saved-network authentication, group-key
renewal and a verified FTP download. Controlled recovery and a release-specific
hardware run were not repeated; these are accepted coverage limits. Historical results for Mbed TLS 3.6.8 remain
in Git/local records rather than being attributed to this replacement.

## Platform and supplicant assessment

The following findings are `SOURCE_REVIEWED`. The FatFs mount fixes are
integrated through two reproducible patches, and the full selected supplicant
snapshot is upgraded. The earlier release smoke covers lwIP/Mbed TLS; subsequent
debug/release smokes cover the combined FatFs/supplicant update as described below.
Hardware coverage must not be inferred from host tests or compilation.

### libn3ds: no applicable update required

The upstream head inspected for this assessment was
[`a3975be4d544a0a60406b9570e504092b43f1ea2`](https://github.com/profi200/libn3ds/commit/a3975be4d544a0a60406b9570e504092b43f1ea2).
Relative to our `ccbb6a94` pin, it changes only ARM11 `mmu.c` and `pdn.c` for
optional QTMRAM mapping and power setup. firmftp enables neither `HAS_QTMRAM`
nor `CORE123_INIT`. With those settings, both files preprocess identically after
normalizing the source filename used by assertions. No nested FatFs pin changes
accompany this update. Keep the existing platform pin; this comparison does not
establish that unrelated platform code is free of defects.

### FatFs: retain the fork, apply focused mount fixes

At this assessment, the WonderfulToolchain fork's `main` pointed to our
[`1cb54bc00235c93b33c76b0de4267bc10015562d`](https://github.com/WonderfulToolchain/wf-fatfs/tree/1cb54bc00235c93b33c76b0de4267bc10015562d)
pin. Its official-source branch is R0.16 patch 1. ChaN's
[patch list](https://elm-chan.org/fsw/ff/patches.html) provides
[patch 2](https://elm-chan.org/fsw/ff/patch/ff16p2.diff), rather than a new API
release. Two findings affect our enabled FAT path:

| Finding | Evidence and integrated fix |
| --- | --- |
| Oversized FAT-size field (CVE-2026-6682) | A synthetic 70,000-sector FAT32 volume with two FATs and a size field of `0x80000258` mounts on the pinned code. A four-byte file operation attempts three out-of-range writes, rejected by the host fake. The official `fasize < 0x200000` guard rejects mounting with `FR_NO_FILESYSTEM` and no writes. Normal size 600 remains valid. Other oversized boundary probes are also rejected by the candidate. |
| Zero cluster size in the fork | With `FF_WF_CACHE_CLUSTER_SHIFT=1`, the fork evaluates `__builtin_clz(fs->csize)` before checking zero. A zero sectors-per-cluster field triggers UBSan in the actual selected `ff.c`; patch 2 alone does not fix it. Moving the existing zero/power-of-two check before calculating the shift rejects zero and non-power-of-two inputs without sanitizer errors; the valid control still works. |

These tests use an in-memory fake disk, never physical media. They demonstrate
parser/operation behavior and undefined C behavior, not a hardware crash or
remote FTP exploit. The public SD adapter passes sector requests to SDMMC without
a software capacity check at that layer; it is inappropriate to assume that
hardware rejection makes malformed geometry harmless. The private NAND mount is
read-only and has its own bounds checks.

The other patch-2 changes concern exFAT, which is disabled. Volume-label APIs and
64-bit/GPT support are also disabled. For long names, our UTF-8 `FILINFO` buffer
has 765 data bytes plus terminator, and the FTP adapter checks termination and
length before copying. The Unicode compression update offers no size benefit for
our fixed CP437 configuration. These are scoped applicability checks, not a
complete malformed-filesystem audit.

Keep the fork: its enabled contiguous-read/write batching, cached cluster shifts
and aligned little-endian accesses are deliberate platform optimizations.
Replacing it with vanilla FatFs would discard those along with fork interfaces.
The official patch applies to an isolated fork copy after adapting load-helper
names in its context; the added checks retain upstream semantics. Candidate
patch 2 plus reordered cluster validation passes the existing actual-FatFs
root/alias and file-management/locking/rollback host tests with ASan/UBSan.
The integrated patches and hashes are recorded in the dependency recipe.
`tests/host/test_fatfs_geometry.c` permanently checks malformed FAT sizes and
cluster sizes, rejects any write on failed mounts, and verifies read/write/sync
on a valid volume before and after rejected mounts. No malformed-media hardware
test is needed.

### wpa_supplicant: full selected snapshot upgraded

The pin advances from `9c6ac75f731c` to
[`4c3c58ba96d2f7984e236d0bb25a08d3464e4243`](https://git.w1.fi/cgit/hostap/commit/?id=4c3c58ba96d2f7984e236d0bb25a08d3464e4243).
Both are development commits descended from `hostap_2_11`. The complete upstream
graph places `hostap_2_12` and the advertised `hostap_2_12_1` tag on diverged
histories: neither contains the new pin, and the pin contains neither tag.
Use the exact commit identity rather than assigning a release number based on
chronology.

All 266 files in the existing selection now come from that snapshot; 44 changed,
including seven of the nineteen compiled upstream C files. The gitlink,
inventories, original hashes, helper provenance and diagnostic label advance
together. The sole native-include patch and the two extracted OS helpers are
unchanged. Reconstruction verifies the full selection against pinned upstream.
The upgrade includes ordinary changes as well as fixes; it does not import the
upstream daemon or enable unsupported protocols.

Much of the delta concerns disabled PQC, encrypted association, MLO/security
profiles, management-frame keys and PMKSA caching. Changed helper signatures are
internal to the selected upstream files for our current use. Existing native
adapters compile unchanged. Tests exercise independent four-way/group-key
vectors, key-reinstallation protection, invalid MIC/replay/truncation, bounded
queues/heap/timers/RNG and 20,000 malformed inputs under ASan/UBSan.

The update includes
[`c34fb28e19cbdb4a97fb1d676c9ea5fe4f097678`](https://git.w1.fi/cgit/hostap/commit/?id=c34fb28e19cbdb4a97fb1d676c9ea5fe4f097678),
which replaces ordinary `os_memset` with `forced_memzero` for both temporary PTK
derivation buffers. This hardens sensitive stack-data lifetime against dead-store
elimination; it is not a demonstrated key leak or a requirement to move
cryptography off the stack. Crash stack dumps must still be treated as sensitive.

The integration passed the full host suite, including C ASan/UBSan and Python
regressions. Both native variants pass FIRM/layout validation. Debug compiler frame reports
show M3 growing from 984 to 992 bytes, with group exchange (1008), M1 (968) and
PTK derivation (384) unchanged. These are individual frames, not whole-stack
bounds. Optimized release disassembly retains the volatile-indirect zeroing calls
for the 160-byte temporary PTK buffer and 76-byte derivation input. This confirms
these stores survive this compiler/configuration; it is not a universal erasure
proof.

A scoped debug smoke on New 3DS XL passed operator-confirmed cold launch, NAND
NWM v11264 and saved WPA2/DHCP startup, mDNS and verified FTP downloads. Pi logs
confirm three completed group-key renewals after the latest association and a new
pairwise exchange after an eight-second AP outage; a subsequent download matched.
Console logs confirm the new supplicant pin, clean recovery and exit cleanup,
and no error-level messages. Homebrew FTPd was reachable afterward. This also
exercises ordinary FatFs mounting/reads and diagnostic log writes, not upload or
malformed-media behavior. A release smoke additionally passed cold NAND startup,
verified reads before/after a short AP outage and clean teardown, with homebrew
FTPd reachable afterward. Its initial association disconnected during EAPOL wait;
a clean automatic retry reached service readiness. The cause was not established.
Legacy security, other models and long-duration reliability remain outside these
smokes; group-key renewal was specifically checked in debug. Subsequent
[saved-profile checks](SYSTEM-NETWORKS.md#hardware-coverage) with the same dependency
selection cover WPA1/AES, WEP-128 and Open startup, DHCP and fallback in both
variants, plus release hidden-profile and failed-profile rotation. These extend
coverage beyond the initial upgrade smokes; they do not retest WPA1/TKIP or
legacy rekey on the new pin.

The [upstream advisory index](https://w1.fi/security/) was also checked through
2026-5. The pin already contains the fixes named by 2026-3 (SAE H2E), 2026-4
(mesh AMPE) and 2026-5 (RADIUS), and those features are not selected. This adds to
the earlier PMKSA/multi-link applicability review; it is not a blanket audit of
all upstream features.

## Validation for a future upgrade

Keep the upstream comparison and selected-file inventory explicit. Update the
gitlink, pin, original hashes and patch recipes together, then reconstruct sources.
Run crypto vectors, actual-lwIP and supplicant regressions plus the full host
suite. Build both native variants and inspect map/layout changes. Request only
the hardware smoke relevant to changed behavior after packaging; this assessment
does not authorize relabeling existing bundles or infer a hardware pass for new
dependencies.

## Manual updater extension

Mbed TLS 4.3.0 and expanded ARM11 PSA primitives now support verified HTTPS;
the earlier primitive-only advisory scope does not cover this added surface.
See [updates](UPDATES.md) and [cryptography](CRYPTO.md) for enabled features,
resource bounds and current validation. ARM9 retains its hash-only configuration.
