# Native upstream supplicant port

The original M4-002 port replaced the local WPA handshake with upstream
wpa_supplicant. WPA2/CCMP has since passed repeated hardware tests; current
WPA1/TKIP and WPA1/AES now have scoped initial-connection/FTP hardware passes.
Explicit INI WEP-128/open-system/slot 0/static IPv4 also passed login, listings
and download after the credential lifetime correction. WPA2/TKIP, other WEP
configurations and legacy rekey remain hardware-pending. See [current evidence](STATUS.md).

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

`wifi_auth_receive` borrows at most 512 bytes and copies pending RX into four slots.
Upstream `ether_send` and `set_key` callbacks accept work into eight copied slots.
These callbacks report queue acceptance, not hardware completion. The application
executes actions in order, with existing HTC credit deadlines and control/data
SYNC ordering around each key operation. It stops processing further upstream RX
while actions are outstanding. A queue overflow or transport failure stops the
whole link; no failed submission can satisfy the IP gate. The upstream completed
state alone is insufficient: both key commands must be submitted/synchronized and
all pending actions/RX drained before DHCP can start.

The selected firmware profile uses the 51-byte key command: wire cipher 2 is
WEP, 3 is TKIP and 4 is CCMP. CCMP and initial WPA1/TKIP connection have physical-console validation;
generic Linux bitmask enums are not used. Upstream supplies a 32-byte TKIP key
in TK/station-Tx-MIC/station-Rx-MIC order; the adapter copies those bytes unchanged
for both PTK and GTK installation. Calico instead stores the PRF output and
decrypted GTK directly in `WpaKey`: its `tx`/`rx` fields reflect the
authenticator's order. Its driver reverses those fields when sending the key.
Upstream wpa_supplicant has already made that conversion before our callback.
Independent vectors verify the temporal key and both directional MIC keys for
initial PTK, GTK and GTK renewal. Optional
`KEY_FLAG_PAIRWISE_NEXT` receive-only preinstallation returns unsupported, selecting
upstream's documented normal-install fallback after M4. The unused optional
MLME-protection callback also returns unsupported. All other unsupported key
algorithms/flags fail closed. GTK updates retain the existing bounded ordered
transaction; duplicate M3/GTK fixtures never reinstall their keys. PTK0 rekey is
explicitly denied using upstream's existing policy; recoverable session loss uses
the current [reconnection lifecycle](ARCHITECTURE.md).

## Cryptography, randomness and diagnostics

Unmodified MbedTLS 3.6.5 provides SHA-1/AES-128/CTR_DRBG; TinyCrypt provides SHA-256.
Existing bounded device entropy acquisition produces 32 fresh bytes used as a
private supplicant DRBG seed. The seed callback is one-shot and clears its input.
No timer seed, fixed native nonce, or host pool fallback. A public RNG interface
allows deterministic independent host vectors; that adapter is not linked into
FIRM. The DRBG uses its bounded request budget; every association obtains fresh device
entropy. Service itself has no total lifetime limit. Initialization/RNG failure cannot authenticate.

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

Explicit modes are WPA2-Personal/AES (default), WPA1-Personal/TKIP,
WPA1-Personal/AES, WPA2-Personal/TKIP, and static WEP (5/13/16-byte keys).
WPA1 uses vendor IE 00:50:f2:01 and descriptor 254; WPA2 uses RSN IE 48 and
descriptor 2. The selected cipher must appear in the pairwise list and exactly
match the group cipher. There is no auto mode or silent downgrade. WPA1/RSN
parsing still rejects duplicate/truncated IEs and unsupported security suites.

The existing NWM host-auth=1 path remains responsible for transporting EAPOL to
the host; the upstream supplicant owns WPA1's separate group-key exchange as
well as WPA2's initial GTK and rekey. Host crypto already included upstream
MD5/HMAC/RC4; no new crypto implementation or dependency patch was necessary.

For WEP, the host creates the best-effort data stream. Shared-key authentication
installs keys before CONNECT; open-system authentication installs them after the
association event, matching the user's native NWM module
([inspection and ordering](WEP-NATIVE-ORDER.md)). Only the configured key is
installed, with GROUP|TX usage in its selected slot. Empty slots are omitted;
no filler keys are generated. Native NWM's static installer uses NO_SYNC, so
WEP does not send the barriers retained around WPA key transitions. Submission
failure prevents IP startup, and readiness is set only after the selected key
command completes. This is command-submission readiness, not proof of working
radio encryption. The established best-effort stream setup remains unchanged.
The firmware
performs the selected open-system/shared-key authentication and data encryption.
The association IE is explicitly cleared, and no EAPOL handshake runs. A successful
key submission is not association or proof of the right WEP key; IP waits begin
only after association. A wrong key can therefore appear as an IP timeout.
With static addressing, even FTP-ready status does not prove encrypted traffic:
the failed `LEGACY-WIFI-WEP-001` run received no data despite reaching that state.
That build omitted stream creation on WEP because it was inside the WPA-only
handshake path. Correcting the ordering alone did not restore traffic:
`WEP-DATA-STREAM-001` again recorded zero data/ARP frames after association.
Initializing all four slots also failed to restore traffic in
`WEP-KEY-SLOTS-001`: four commands/eight SYNCs submitted, no reported WMI
command error, but zero received data/ARP frames. The operator then confirmed
that the same connection information works in 3DS System Settings.
The native ordering correction also failed in `WEP-NATIVE-ORDER-001`: no
received data frames or FTP sessions. The next diagnostic reads target-side
packet/error counters while retaining the same connection sequence.
Calico populates four slots before CONNECT for shared-key auth, and GBATEK's
[WEP cipher-key documentation](https://problemkaputt.de/gbatek.htm#dsiatheroswifiwmichannelandcipherfunctions)
describes it as required on DSi. Its applicability to the 3DS NWM firmware
remains unproven: native NWM iterates only nonempty stored slots. The failed ordering retry retained four slots to isolate that change.
`WEP-TARGET-STATS-001` then returned 12 valid reports with 445 decryption errors
and zero key-cache misses; no host data arrived. `WEP-NATIVE-KEY-001` removed
filler keys and matched the native installer's NO_SYNC choice, but still failed.
The actual credential handoff bug was then found: startup/reload erased the INI
WEP key before delayed authentication read it. `WEP-KEY-LIFETIME-001` retains the
key in private credential material until authentication copies it. With no radio
sequence change, the physical retry passed login/listings and a 561,636-byte
download, with zero decryption errors and clean teardown.
[Scoped result](../tests/hardware/WEP-KEY-LIFETIME-001-result.json).
No key bytes or fingerprints are logged; other WEP configurations remain untested.
Disconnect/rescan deletes all four key slots before another connection. WEP
configuration and queued keys are wiped along the existing cleanup paths.

TKIP MIC-error events use the bounded two-byte WMI layout (key ID/multicast).
The adapter requests an upstream-authenticated error report, stops data traffic,
and unwinds the link. Recovery conservatively waits 60 seconds after **one** MIC
failure, rather than waiting for a second error. This can cause an extra outage
on an isolated error but cannot reconnect early after repeated errors. The hold
lives outside the cleared association state, remains cancellable, and also applies
if sending the error report fails. Malformed events fail visibly.

Saved network types 4/5/6/7 map to those explicit WPA/cipher modes with their cached
PMKs. A controlled WEP-128 save confirms raw keys at 0x68 (text at 0x28). Saved WEP
uses the raw key with a type-derived length, slot 0 and open-system authentication;
other authentication/slot choices require explicit INI settings. Legacy hardware modes require testing.

Source: [Calico cipher/connect definitions](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/include/calico/dev/ar6k/wmi.h)
and [WEP setup/TKIP key ordering](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/nds/arm7/wifi.twl.32.c).
The known NWM host-auth profile is recorded in [M3-NETWORK](M3-NETWORK.md).
These sources establish command layouts, not a hardware pass for the new modes.
The [3dbrew security enumeration](https://www.3dbrew.org/wiki/Nintendo_Zone#Beacon_payload_format)
provides saved-profile mode numbering; the [config save format](https://www.3dbrew.org/wiki/Config_Savegame#Network_structure)
describes the cached PMK fields.

The original adapter misread those Calico fields as station-relative and swapped
the MIC halves a second time. Build `4e4bd03d3db6` consequently installed the
wrong directional keys: the first WPA1/TKIP hardware run sent M4 and installed
the PTK, then twice received firmware MIC-error events before acquiring a GTK.
Credentials matched the operator's settings. The corrected ordering is
source-reviewed and regression-tested; build `5145d50dab1e` subsequently passed initial WPA1/TKIP connection and FTP
traffic with no MIC warnings. Independent file hashes and later GTK renewal
remain unreported; see [result](../tests/hardware/TKIP-KEY-ORDER-001-result.json).
See Calico's [direct PTK derivation and GTK copies](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/source/dev/wpa.c)
alongside its driver callback, rather than interpreting field names in isolation.

Upstream also supports WPA3-Personal, but this port does not enable SAE or PMF.
Future WPA3 needs upstream SAE and its cryptographic backend, a verified way to
exchange SAE authentication management frames (or firmware offload), and PMF
including management integrity keys and protected-frame handling. The existing
NWM interface has not established those capabilities. Host software support does
not establish radio-firmware support; this may be a firmware limitation.
A WPA2 connection to a mixed WPA2/WPA3 AP is not WPA3. WPA3-Enterprise is separate
and outside this work. This note records feasibility requirements, not a promise.

## Evidence and coverage limits

`make test-host` compiles the real upstream source with ASan/UBSan. Coverage:
independent HMAC/PTK/M2/M3/M4/GTK/RFC3394/PBKDF2 vectors; replay and no reinstall;
wrong key, malformed/truncated data, RSN mismatch; deferred RX/queue overflow;
heap exhaustion/coalescing/cleanup; RNG failure/default seed; timer wrap/cancel;
20,000 supplicant fuzz inputs; full native-preflight fake transport with credit,
key/sync errors, cancellation, DHCP/link loss and GTK during IP traffic.
A separate regression checks incoming IP still reaches lwIP in FTP SERVING.
The existing actual-lwIP and actual-FTP protocol suites remain required.

The new legacy-mode fixtures independently generate WPA1/TKIP, WPA1/AES and
WPA2/TKIP M2/M4/group replies using Python hashlib/HMAC and cryptography46.0.5
RC4-drop256/AES-wrap. Tests exercise the real upstream supplicant, GTK renewal,
duplicate-key protection, bad MIC/replay/truncation, WEP key slots/lengths,
explicit AP-policy selection, WEP association/DHCP and failed key submission,
and native/host INI parity. WPA1/TKIP and [WPA1/AES](../tests/hardware/LEGACY-WIFI-AES-001-result.json) have
scoped initial-connection/FTP hardware passes, as does explicit WEP-128 with
open-system auth, slot 0 and static IPv4. The credential regression follows actual
INI parsing, preparation, config erasure and delayed key submission. WPA2/TKIP,
other WEP configurations and legacy rekey remain pending.
