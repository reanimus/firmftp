# Native upstream supplicant port

M4-002 replaces the original local WPA handshake. Source-reviewed and host-tested;
physical-console authentication/GTK renewal with this implementation is pending.
Prior M3 results validate the radio profile and previous builds, not this port.

## Imported implementation

Pinned upstream hostap/wpa_supplicant commit
[`9c6ac75f731cf64f7b91af95325caa1a49f9676e`](https://git.w1.fi/cgit/hostap/commit/?id=9c6ac75f731cf64f7b91af95325caa1a49f9676e)
(2026-10-07), BSD-3-Clause. `libraries/wpa_supplicant.upstream.json` records original
file hashes, the local header hash, and provenance of two exact OS helper functions.
`patches/wpa_supplicant-native-includes.patch` excludes socket headers on bare metal.
No upstream authentication algorithm or state-machine edits. Wrappers select the
compiled units; normal builds use only the vendored snapshot and never fetch.
The upstream `os_unix.c` copy is provenance-only, not compiled.

Linked upstream components own four-way/group-key exchange, EAPOL replay/MIC/key
data processing, AP RSN/RSNXE comparison, key-reinstallation protections,
PBKDF2/HMAC/PRF and AES wrap/unwrap. The application still owns bounded private
configuration, AP selection/profile restrictions, NWM transport, shutdown and IP
readiness. It does not use the upstream command-line daemon, control sockets,
Linux driver, or Linux event loop. This is an embedded port of upstream's security
state machines, not a replacement state machine that merely calls its crypto.

The old local `wifi_keys.c`/`wifi_group.c` algorithms are removed; `wifi_crypto.c`,
`wifi_unwrap.c`, and `wifi_psk.c` are compatibility/input/cancellation adapters around
upstream operations. Independent public vectors remain in tests. Obsolete tests
for the old private API were replaced by `test_wpa.c` and updated full-preflight
integration tests. Exact old source remains in the immutable M4-001 source bundle.

## Native execution and ownership

One ARM11 application event loop; no security work in IRQs. Upstream allocations
use a separate fixed 128 KiB FCRAM arena in `.ftp_work`, cleared by native FTP startup.
Allocation failure returns an error, free wipes blocks, and blocks coalesce.
Heap usage/high-water marks appear in sanitized logs; the host exchange returns
all allocations to zero after teardown. This is independent of lwIP's pool and
FTP's bounded storage buffers. No upstream allocation reaches the general heap.

The OS adapter supplies monotonic milliseconds extended across 32-bit wrap, 16
bounded timeout slots, real registration/cancellation and bounded timer dispatch.
PMKSA caching is disabled. A 6-second outer authentication deadline and bounded
transport waits remain authoritative; retries cannot extend that deadline.
An invalid MIC can be silently discarded by upstream and result in AUTH_TIMEOUT;
a timeout in an ordinary run is not proof of a wrong password.

`wifi_auth_receive` borrows at most512 bytes and copies pending RX into four slots.
Upstream `ether_send` and `set_key` callbacks accept work into eight copied slots.
These callbacks report queue acceptance, not hardware completion. The application
executes actions in order, with existing HTC credit deadlines and control/data
SYNC ordering around each key operation. It stops processing further upstream RX
while actions are outstanding. A queue overflow or transport failure stops the
whole link; no failed submission can satisfy the IP gate. The upstream completed
state alone is insufficient: both key commands must be submitted/synchronized and
all pending actions/RX drained before DHCP can start.

The selected firmware profile uses the already hardware-tested 51-byte CCMP key
command with wire cipher4; generic Linux crypto enums are not used. Optional
`KEY_FLAG_PAIRWISE_NEXT` receive-only preinstallation returns unsupported, selecting
upstream's documented normal-install fallback after M4. The unused optional
MLME-protection callback also returns unsupported. All other unsupported key
algorithms/flags fail closed. GTK updates retain the existing bounded ordered
transaction; duplicate M3/GTK fixtures never reinstall their keys. PTK0 rekey is
explicitly denied using upstream's existing policy; automatic reconnect is M6 work.

## Cryptography, randomness and diagnostics

Unmodified MbedTLS 3.6.5 provides SHA-1/AES-128/CTR_DRBG; TinyCrypt provides SHA-256.
Existing bounded device entropy acquisition produces 32 fresh bytes used as a
private supplicant DRBG seed. The seed callback is one-shot and clears its input.
No timer seed, fixed native nonce, or host pool fallback. A public RNG interface
allows deterministic independent host vectors; that adapter is not linked into
FIRM. DRBG reseeding is disabled for the bounded one-hour service; a new launch
obtains fresh device entropy. Initialization/RNG failure cannot authenticate.

Upstream text/hexdump/key logging is compiled out. Logs contain the upstream pin,
state, aggregate ignored-frame/queued-action counters, completed submissions,
heap usage/high-water and existing build/stage/network diagnostics. They do not
claim unavailable internal MIC/replay counters. Crash stack dumps remain sensitive,
as previously agreed; no special edits to upstream crypto are made to hide stacks.
ARM9 cleanup and local shutdown behavior are retained.

Debug GCC stack-usage output was inspected: largest new upstream handshake frames
are 1008 bytes (group), 984 (M3), 968 (M1). Existing RX 1576 and IP-TX 1552 frames can
nest through bounded transport polling; pending-auth RX is queued, preventing
recursive entry into upstream. The existing 8 KiB ARM11 core0 stack is retained.
These static frame sizes are not a measured hardware stack high-water result.

## Scope and future modes

Enabled native mode remains explicit WPA2-Personal/CCMP with optional AP PMF,
2.4GHz, the known NWM firmware/profile. No security downgrade is added.
WPA/TKIP and WEP code exists upstream and the selected snapshot includes relevant
primitives, but their native key/connect mapping and configuration are **not yet
implemented or hardware verified**. The earlier request for those modes remains
follow-up work, not an advertised capability.

Upstream also supports WPA3-Personal, but this port does not enable SAE or PMF.
Future WPA3 needs upstream SAE and its cryptographic backend, a verified way to
exchange SAE authentication management frames (or firmware offload), and PMF
including management integrity keys and protected-frame handling. The existing
NWM interface has not established those capabilities. Host software support does
not establish radio-firmware support; this may be a firmware limitation.
A WPA2 connection to a mixed WPA2/WPA3 AP is not WPA3. WPA3-Enterprise is separate
and outside this work. This note records feasibility requirements, not a promise.

## Evidence and next gate

`make test-host` compiles the real upstream source with ASan/UBSan. Coverage:
independent HMAC/PTK/M2/M3/M4/GTK/RFC3394/PBKDF2 vectors; replay and no reinstall;
wrong key, malformed/truncated data, RSN mismatch; deferred RX/queue overflow;
heap exhaustion/coalescing/cleanup; RNG failure/default seed; timer wrap/cancel;
20,000 supplicant fuzz inputs; full native-preflight fake transport with credit,
key/sync errors, cancellation, DHCP/link loss and GTK during IP traffic.
A separate regression checks incoming IP still reaches lwIP in FTP SERVING.
The existing actual-lwIP and actual-FTP protocol suites remain required.

M4-002 asks for one cold WPA2/DHCP/concurrent FTP run and observation of GTK renewal
on the documented console/AP. Full ten-minute memory diagnostics and wrong-key
hardware regression on this port remain pending after that first integration
check. Known-good M3 rollback is `dist/m3-debug-1112370024d7`; M4-001 is preserved
as `dist/m4-debug-b296907bb8e3` but has no hardware pass.
