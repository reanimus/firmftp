# Native upstream supplicant port

WPA authentication uses upstream wpa_supplicant with bounded native adapters.
[Support guidance](RELEASE.md) distinguishes tested modes from coverage gaps.

## Imported implementation

Pinned upstream hostap/wpa_supplicant commit
[`4c3c58ba96d2f7984e236d0bb25a08d3464e4243`](https://git.w1.fi/cgit/hostap/commit/?id=4c3c58ba96d2f7984e236d0bb25a08d3464e4243)
BSD-3-Clause. `libraries/wpa_supplicant.upstream.json` records original
file hashes, the local header hash, and provenance of two exact OS helper functions.
`patches/wpa_supplicant-native-includes.patch` excludes socket headers on bare metal.
No upstream authentication algorithm or state-machine edits. Wrappers select the
compiled units; normal builds use only the vendored snapshot and never fetch.
The upstream `os_unix.c` copy is provenance-only, not compiled. The entire
existing source selection uses this development snapshot; it is not labeled as a
numbered upstream release. Feature selection and native adapters are unchanged.

Linked upstream components own four-way/group-key exchange, EAPOL replay/MIC/key
data processing, AP RSN/RSNXE comparison, key-reinstallation protections,
PBKDF2/HMAC/PRF and AES wrap/unwrap. The application still owns bounded private
configuration, AP selection/profile restrictions, NWM transport, shutdown and IP
readiness. It does not use the upstream command-line daemon, control sockets,
Linux driver, or Linux event loop. This is an embedded port of upstream's security
state machines, not a replacement state machine that merely calls its crypto.

`wifi_crypto.c`, `wifi_unwrap.c` and `wifi_psk.c` provide compatibility, input and
cancellation adapters around upstream operations. Independent public vectors and
full-preflight integration tests exercise the real upstream implementation.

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

The session validates the NWM envelope, association, peer addresses and explicit
active stages before forwarding EAPOL to the supplicant. Short and non-Key EAPOL
are left to upstream's discard policy; packets over the adapter's 512-byte limit
are counted and discarded without copying. Key diagnostics are read only from a
sufficiently sized EAPOL-Key frame. These packet discards do not stop service or
extend authentication deadlines. Transport-envelope and lifecycle violations
remain errors; the historical no-supplicant M1 probe retains strict validation.

`wifi_auth_receive` borrows at most 512 bytes and copies pending RX into four slots.
Upstream `ether_send` and `set_key` callbacks accept work into eight copied slots.
These callbacks report queue acceptance, not hardware completion. The application
executes actions in order, with existing HTC credit deadlines and control/data
SYNC ordering around each key operation. It stops processing further upstream RX
while actions are outstanding. Timer dispatch checks the same gate before each
callback, including when an earlier callback in the same pass queued an action;
due timers remain registered until submission completes. A queue overflow or
transport failure stops the whole link; no failed submission can satisfy the IP gate. The upstream completed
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

Unmodified Mbed TLS 3.6.8 provides SHA-1/SHA-256/AES-128/CTR_DRBG.
The shared digest adapter owns SHA-256 lifecycle and compiler-resistant context
erasure; ARM9 uses the same hash backend without compiling Wi-Fi crypto.
Existing bounded device entropy acquisition produces 32 fresh bytes used as a
private supplicant DRBG seed. The seed callback is one-shot and clears its input.
No timer seed, fixed native nonce, or host pool fallback. Stored-nonce reservation
and marker-writing APIs have been removed. Historical auth-file validation remains
for host compatibility checks and migration; accepting an old key file never
uses its stored nonces. Native loading uses the unified INI or saved NAND profiles.
The disabled bad-key/absent-AP payload modes have also been removed; host
wrong-key tests drive the normal session with deliberately incorrect credentials.
Retired error enum values remain reserved so existing diagnostic numbers do not
shift. A public RNG interface
allows deterministic independent host vectors; that adapter is not linked into
FIRM. The DRBG uses its bounded request budget; every association obtains fresh device
entropy. Service itself has no total lifetime limit. Initialization/RNG failure cannot authenticate.

Upstream text/hexdump/key logging is compiled out. Logs contain the upstream pin,
state, aggregate ignored-frame/queued-action counters, completed submissions,
heap usage/high-water and existing build/stage/network diagnostics. They do not
claim unavailable internal MIC/replay counters. Crash stack dumps remain sensitive,
no special edits to upstream crypto are made to hide stacks.
ARM9 cleanup and local shutdown behavior are retained.

Debug GCC stack-usage output was inspected: largest upstream handshake frames
are 1008 bytes (group), 992 (M3), 968 (M1). Existing RX 1576 and IP-TX 1552 frames can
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
With static addressing, even FTP-ready status does not prove encrypted traffic.
The validated key is retained in `WifiAuthMaterial` after INI cleanup until
its command is constructed; explicit and saved profiles use the same handoff.
No key bytes or fingerprints are logged. Other WEP configurations remain untested.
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
The known NWM host-auth profile is recorded in [NETWORK](NETWORK.md).
These sources establish command layouts, not a hardware pass for the new modes.
The [3dbrew security enumeration](https://www.3dbrew.org/wiki/Nintendo_Zone#Beacon_payload_format)
provides saved-profile mode numbering; the [config save format](https://www.3dbrew.org/wiki/Config_Savegame#Network_structure)
describes the cached PMK fields.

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

## Regression coverage

`make test-host` compiles the real upstream source with ASan/UBSan. Coverage:
independent HMAC/PTK/M2/M3/M4/GTK/RFC3394/PBKDF2 vectors; replay and no reinstall;
wrong key, malformed/truncated data, RSN mismatch; deferred RX/queue overflow;
heap exhaustion/coalescing/cleanup; RNG failure/default seed; timer wrap/cancel;
20,000 supplicant fuzz inputs; full native-preflight fake transport with credit,
key/sync errors, cancellation, DHCP/link loss and GTK during IP traffic.
Session-boundary regressions cover short, non-Key and oversized EAPOL during
FTP service, followed by a successful GTK exchange, and enumerate allowed/rejected
stages with and without IP enabled. Driver callback tests cover invalid key
indices, peer addresses, algorithms, lengths, sequence bounds and flags; valid GTK
slots preserve copied ownership and erase completed actions. Timer tests verify
that queued native work pauses remaining callbacks until submission completes.
A separate regression checks incoming IP still reaches lwIP in FTP SERVING.
The existing actual-lwIP and actual-FTP protocol suites remain required.

The legacy-mode fixtures independently generate WPA1/TKIP, WPA1/AES and
WPA2/TKIP M2/M4/group replies using Python hashlib/HMAC and cryptography 46.0.5
RC4-drop256/AES-wrap. Tests exercise the real upstream supplicant, GTK renewal,
duplicate-key protection, bad MIC/replay/truncation, WEP key slots/lengths,
explicit AP-policy selection, WEP association/DHCP and failed key submission,
and native/host INI parity. The credential regression follows actual
INI parsing, preparation, config erasure and delayed key submission. WPA2/TKIP,
other WEP configurations and legacy rekey remain pending.

The current pin has scoped New 3DS XL debug/release hardware passes for cold NAND
firmware/saved-WPA2 startup and short AP-outage recovery with hash-verified
downloads; debug additionally checked group-key renewal. Exit cleanup was logged
clean and homebrew FTPd was reachable afterward. Release recovered an initial
association disconnect through normal retry; its cause was not established.
Subsequent debug/release saved-profile checks with this pin also passed WPA1/AES
and WEP-128/open-system/key slot 0/DHCP fallback; release additionally covers
hidden WPA2/WEP/Open and failed-profile rotation. See
[saved-network coverage](SYSTEM-NETWORKS.md#hardware-coverage). WPA1/TKIP and legacy
rekey were not retested on this pin; these checks do not establish long-duration
reliability across every security mode.
