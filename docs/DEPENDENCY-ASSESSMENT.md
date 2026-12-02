# Dependency assessment

Assessment: 2026-12-01, against the pins in [Dependencies](DEPENDENCIES.md).
Status: `SOURCE_REVIEWED`, `HOST_TESTED` and `BUILD_VERIFIED` for both native
variants, with a scoped release `HARDWARE_PASS` on New 3DS XL. lwIP now uses the reviewed upstream snapshot in full for the existing
selected file set. Mbed TLS is upgraded to 3.6.8, including SHA-256, and
TinyCrypt is removed from the build and submodule selection. This covers the
selected-source diffs to named snapshots, not a complete security audit or later
upstream changes.

## Findings and priorities

| Component | Finding | Next action |
| --- | --- | --- |
| TinyCrypt (retired) | Upstream ended maintenance. SHA-256 callers now use Mbed TLS; TinyCrypt is no longer linked. | No outstanding TinyCrypt migration. Existing immutable bundles retain their original sources/notices. |
| Mbed TLS | Updated to 3.6.8, with 26 selected source/header/license files and shared SHA-256 lifecycle/erasure adapters. ARM9 is hash-only. | Cold NAND startup, saved networking, read-only FTP and shutdown smoke passed. Plan the longer-term migration before the 3.6 support endpoint. |
| lwIP | Updated to the reviewed 2.2.2-dev snapshot, including security and ordinary fixes. Configuration and selected files are unchanged. | Host/native checks and a scoped release smoke cover integration. Preserve retained-query cleanup and the IPv4 statistics correction; hardware renewal/recovery is not covered by this smoke. |
| wpa_supplicant | The selected PMKSA lookup contains the published network-context/AKMP checks; the adapter also disables caching. | Verify release-tag ancestry using a complete isolated upstream graph. Do not call a shallow snapshot a released version merely from its date. |
| libn3ds / FatFs | Exact selected platform sources and patches reconstruct successfully. The nested FatFs source identifies itself as R0.16 with patch 1. | Compare upstream storage/platform changes separately; reproducibility and existing host tests do not establish advisory currency. |
| Toolchain / CI | Dependency and container identities are pinned, but the native CI runner uses `ubuntu-latest`; formatting uses `ubuntu-24.04`. Local and CI container digests differ. | Decide whether to pin the runner and align or explicitly document the two environments. Do not silently upgrade the operator's Python 3.9 floor. |

TinyCrypt's maintenance statement is in its
[pinned README](https://github.com/intel/tinycrypt/blob/cf24c907a61c01bc2c4e1ee0ae24457c27a840a2/README).
Mbed TLS's [3.6.8 release notes](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.8)
give 28 March 2027 as the 3.6 support endpoint and recommend TF-PSA-Crypto for
crypto-only consumers. That is a migration candidate, not an already validated
drop-in replacement for this bare-metal build.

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
future reviews. The local hostap checkout is shallow, so release ancestry was
not established by this assessment.

### Mbed TLS feature selection and timing

`include/wifi_crypto_config.h` enables SHA-1/SHA-256, AES-128 and CTR_DRBG on
ARM11 and SHA-256 only on ARM9, without TLS,
X.509, PSA, PKCS private-key parsing or elliptic-curve algorithms. The corresponding
TLS/certificate/PSA advisories in the 3.6.8 release notes do not by themselves
establish exposure in this build. Check actual prerequisites when expanding the
selected sources; do not treat this as a blanket exemption for the library.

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
itself as 2.2.2-dev, not a newer stable release. Mbed TLS was compared to the
3.6.8 tag's commit
[`82e69999f91126589a28b70dd75b69fbcabe2711`](https://github.com/Mbed-TLS/mbedtls/commit/82e69999f91126589a28b70dd75b69fbcabe2711).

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

### Mbed TLS: comparison and compatibility

Of the original 22 selected files, nine change: build/config/platform headers, alignment
and common helpers, SHA-1, AES, CTR_DRBG and its public header. The remaining 13
are byte-identical. Specific considerations:

- SHA-1 adds high-word accounting for a single update larger than 4 GiB on
  64-bit hosts; native `size_t` is 32-bit and Wi-Fi inputs are bounded.
- CTR_DRBG resets its request counter to zero and changes the reseed comparison
  to `>=`. Review our explicit reseed interval and failure semantics; do not
  assume a private-counter value is a stable interface.
- AES adds speculative-fallback guards when hardware AES support is compiled.
  Neither AESNI nor ARMv8 AESCE is enabled here. It also adds an unconditional
  include of `constant_time_internal.h`, which needs `constant_time_impl.h`.
  Both are included in the updated inventory, alongside SHA-256 source/header files.
- Alignment/common helper changes affect compiler selection, aliasing and byte
  swaps. Native ARM9/ARM11 compilation remains necessary despite host success.
- Entropy/platform macro additions do not switch our direct CTR_DRBG seed
  callback to an OS entropy source; `MBEDTLS_ENTROPY_C` remains disabled.

In an isolated selected-source candidate, existing supplicant tests (including
20,000 malformed inputs) and entropy/CTR_DRBG known-answer and failure tests
passed under host ASan/UBSan. A separate SHA-256 candidate matched Python hashlib
for 12 message lengths from zero to one million bytes, including padding/block
boundaries, incremental updates, clone/finalize and context erasure. Those isolated checks informed the integration. The integrated full host suite
now passes, including both SHA-256 CPU configurations, and both debug/release
FIRM builds pass validation. None of these checks establishes hardware behavior.

## SHA-256 consolidation

Mbed TLS 3.6.8 now supplies all SHA-256 hashes. `include/digest.h` and
`source/digest.c` own start/update/finish/snapshot/clear behavior, with no heap
allocation and explicit conversion from Mbed TLS's zero-success convention.
Failures clear owned state; snapshots clone through the upstream API. A shared
volatile-store zeroize callback works on both CPUs, without importing the
supplicant into ARM9. Public NWM/radio argument bounds remain unchanged.

Migrated consumers are NAND/CID/firmware integrity, recursive SAVE verification
with final-block zero padding, supplicant vector hashing and the diagnostic
stream's per-block/aggregate hashes. Serialized and wire digests do not change.
Both native builds and all host consumers select the same backend; ARM9 disables
SHA-1/AES/CTR_DRBG through its configuration. TinyCrypt's submodule, source
inventory, build paths and unused notice have been removed. Existing immutable
bundles are unaffected.

Host regressions cover independent known-answer and block-boundary vectors,
streaming/snapshot behavior, failure erasure and both CPU configurations, alongside
existing SAVE/NWM/radio/supplicant/stream tests. Native layout checks pass; ARM9
links the hash-only selection. Debug stack reports show a 424-byte SHA-256
compression frame and 240 bytes per bounded SAVE verification level. These are
individual compiler-reported frames, not a whole-program stack proof. A release cold
NAND firmware/saved-network/DHCP smoke passed on New 3DS XL, including mDNS
discovery, a hash-verified FTP download, clean teardown and operator-confirmed
shutdown/normal boot. This does not establish upload, recovery, lease-renewal,
legacy-security or original-model coverage for the new dependencies. Consolidation does not extend the Mbed TLS 3.6 maintenance window;
plan a separate provider migration before its upstream support endpoint.

## Validation for a future upgrade

Keep the upstream comparison and selected-file inventory explicit. Update the
gitlink, pin, original hashes and patch recipes together, then reconstruct sources.
Run crypto vectors, actual-lwIP and supplicant regressions plus the full host
suite. Build both native variants and inspect map/layout changes. Request only
the hardware smoke relevant to changed behavior after packaging; this assessment
does not authorize relabeling existing bundles or infer a hardware pass for new
dependencies.
