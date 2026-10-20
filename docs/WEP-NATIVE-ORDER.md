# Native NWM WEP key ordering

Evidence: `SOURCE_REVIEWED`; hardware retry `WEP-NATIVE-ORDER-001` failed.
The operator confirmed that the same WEP AP and connection information work
through the 3DS System Settings. The prior firmftp run submitted four keys and
associated, but received no data frames.

The user's existing decrypted NWM CXI was inspected locally, using the bounded
`tools/firmware.py` ExeFS/decompression path and the existing builder's ARM
objdump. No firmware, raw disassembly, network record or key is included here
or in release bundles. The decompressed code is 348,160 bytes, SHA-256
`af2065aa7e3a7922e65136df32d4adb47543be215f6a57d265173fc536b3e44f`.
Its extracted radio blobs match the tested `ar6014-nwm-11264` reference set.
Addresses below use its `0x00100000` code base. They are specific to that binary,
not stable symbols or claims about every NWM version.

## Observed paths

| Address | Observation |
| --- | --- |
| `0x118ea8` | Builds the 51-byte ADD_CIPHER_KEY payload and sends command `0x16`. Index, cipher, usage and length occupy bytes 0–3; key bytes begin at 12 and operation flags are at 44. |
| `0x1190f8` | Walks slots 0–3, skips empty stored keys, and submits each populated WEP slot through `0x118ea8`. Selected TX slot uses usage 3, others usage 1; cipher 2, sequence initialization 3. |
| `0x131c0c`–`0x131c14` | Before the CONNECT builder call at `0x131c4e`, calls the WEP installer only when the live dot11 authentication field is 2 (shared-key). The analogous branch occurs at `0x132b80`–`0x132b88`. |
| `0x1351d8`–`0x135332` | Dispatcher subtracts event base `0x1001`; event `0x1002` takes the association payload path at `0x1352ea`, then calls `0x12e630`. It decodes channel/BSSID and association fields. |
| `0x12e66e`–`0x12e694` | In that CONNECT-event handler, when dot11 authentication is 1, auth mode is 1, pairwise cipher is 2 and the connection has not already been marked connected, calls the WEP installer. |

The authentication/cipher fields are the same live fields forwarded into
CONNECT: context offsets `0x216` (dot11 auth), `0x217` (auth mode), `0x218`
(pairwise cipher). This establishes a distinction absent from the original
firmftp WEP path:

- **Shared-key authentication:** keys precede CONNECT, so they can encrypt the
  authentication challenge.
- **Open-system authentication:** install keys after the association event,
  before allowing IP traffic.

Calico's WEP path always requests shared-key authentication, so its unconditional
pre-CONNECT installation does not establish the correct ordering for our
open-system mode.

## Focused correction and limits

firmftp now selects those two installation points according to `wifi_wep_auth`.
Open-system association timeout/cancellation leaves key actions unsubmitted and
clears them through normal cleanup. A failed key operation cannot start IP. No automatic auth-mode switch or security downgrade is introduced.

The failed `WEP-NATIVE-ORDER-001` retry retained the previous candidate's stream
setup, four populated slots,
selected TX slot and unpredictable unused-slot filler to isolate the ordering
change. The native helper itself only submits nonempty slots; this inspection
does **not** establish that all four slots are required on 3DS. That earlier
DSi-derived experiment did not restore traffic.

Host tests assert both sequences, association timeout/cancellation without
premature open-system key installation, and failure at each key submission.
The new ordering assertion fails against the previous implementation and passes
with the correction. The retry again received zero data/ARP frames and no FTP sessions. Native
ordering alone did not restore traffic. The physical failure mechanism remains
unresolved; the disassembly alone is not a hardware pass.

## Target statistics diagnostic — scoped HARDWARE_PASS

`WEP-TARGET-STATS-001` preserved the preceding WEP keys, ordering, stream, SYNCs,
credentials and IP settings. It adds only a no-body WMI GET_STATISTICS request
(`0x10`) during WEP IP/service polling. Requests are at most once per five
seconds, never wait for credits and never interrupt queued authentication actions.
A missing response after one second, rejected command or unknown report layout
disables sampling for that connection attempt without failing networking.
Transport submission failure is counted and retried at the next five-second
interval. Normal service/recovery/cancellation deadlines remain authoritative.

Reports (`0x100b`) accumulate saturating 32-bit counters in fixed RAM. There is
no periodic log producer: DEBUG snapshots and exit diagnostics print the totals,
request/report/error counts, last report length and elapsed sample time. The
first report may include earlier bootstrap/scan activity; these are target
statistics, not proof of delivery to lwIP or successful reception by the AP.
A timed-out or duplicate report is ignored. Sampling is currently WEP-only;
WPA behavior is unchanged; the scoped telemetry test passed on the one console.

The [GBATEK statistics table](https://problemkaputt.de/gbatek.htm#dsiatheroswifiwmistatisticsfunction)
distinguishes three SDK layouts. The user's NWM binary fingerprint above selects
the middle layout: its dispatcher at `0x13540e` rounds the received length to
four bytes and checks against `0xd8`; its consumer at `0x12f5c6` reads the final
field at `0xd4`. firmftp accepts body lengths `0xd5` through `0xd8` and rejects
other layouts for telemetry rather than applying the newer Linux offsets.
The no-body request builder at `0x135a04` allocates a zero-byte payload and
sends command `0x10` with NO_SYNC at `0x135a18`.
The consumer adds interval values into host totals, so firmftp accumulates
accepted replies rather than keeping only the latest interval.

| Body offset | Target counter | Native read address |
| --- | --- | --- |
| `0x0c` | TX packets | `0x12f5d0` |
| `0x54` | TX failures | `0x12f682` |
| `0x58` | TX retries | `0x12f692` |
| `0x64` | RX packets | `0x12f6c2` |
| `0x88` | RX errors | `0x12f750` |
| `0x8c` | RX CRC errors | `0x12f760` |
| `0x90` | RX key-cache misses | `0x12f770` |
| `0x94` | RX decryption errors | `0x12f77e` |

Interpretation remains conditional on the hardware response: key/decryption
errors would direct investigation toward cipher installation; TX failures/retries
would point toward radio delivery; target RX without host RX would implicate
filtering or forwarding. A missing response is itself useful evidence of target
command progress and must not be interpreted as zero error counters. No register
pokes, raw frame dumps, secret material or persistent target writes are added.


The physical run returned 12 reports with the expected `0xd5`-byte body and no
report errors/timeouts. Totals were TX 7 (no failures/retries), RX 2,489, RX errors
1,708, CRC errors 1,171, key-cache misses 0 and decryption errors 445. Host RX
and FTP sessions remained zero. This validates telemetry and rules out a total
loss of command progress. It does not establish the exact cipher failure or
attribute every counter to this AP. [Result](../tests/hardware/WEP-TARGET-STATS-001-result.json).

## Native static-key installation — HARDWARE_FAIL

`WEP-NATIVE-KEY-001` removes the two remaining differences in the static-key
installer: it queues only the configured slot and does not wrap that operation
in WPA-style SYNC messages. Open-system installation stays after association;
shared-key installation stays before CONNECT. Stream setup, key bytes/slot,
credentials, IP configuration, target telemetry and WPA behavior are unchanged.

The native loop at `0x1190f8` skips zero-length slots (`0x119108`–`0x11910c`).
Its call setup stores zero into the synchronization argument at `0x119130`.
The key builder forwards it at `0x118f16`; the command sender at `0x118008`
only sends a preceding SYNC for values 1/3 and a following SYNC for values 2/3
(`0x11801e`–`0x118026`, `0x118066`–`0x118070`). Zero therefore means NO_SYNC.
This is the initial static-key path, distinct from NWM's generic key setter and
from WPA's transition between clear EAPOL and encrypted data.

The previous DSi-derived filler-slot experiment neither restored traffic nor
established that the 3DS needs all four slots populated. It is removed instead
of retained as an undocumented requirement. No new keys or cryptographic code
are introduced. Initial WEP readiness still requires successful submission;
failed submissions, credit deadline or cancellation cannot start IP. The existing
recovery path deletes all four old slots before the next connection.

Host tests cover each supported key length and selected slot, both authentication
orders, absence of WEP SYNC/filler operations, key failure, credit stalls/deadline,
cancellation, secret cleanup and unchanged WPA handshake/rekey barriers. The
hardware expectation is one key command and zero SYNCs; actual IP/FTP traffic
is the success criterion. Matching the native path is source-backed, but traffic
recovery remains a hypothesis until the operator runs this exact artifact.


## Credential lifetime correction — WEP-KEY-LIFETIME-001

The selected-key/NO_SYNC retry still failed: one key, zero SYNCs, 14 valid
statistics reports and 360 decryption errors, with no host data frames or FTP
sessions. [Result](../tests/hardware/WEP-NATIVE-KEY-001-result.json).

The native caller revealed the missing connection between configuration and
key-command tests. `prepare_network_credentials()` retained PMK/nonce only;
startup and `reload_settings()` then erased all INI keys. Later `radio_continue()`
passed the erased `settings.wep_key` to authentication. Thus all explicit INI WEP
experiments above installed a zero key, independently of their command ordering.
Saved-system profiles repopulated the field after scanning, so they followed a
different lifetime path. The user's System Settings control remains separate
from a firmftp saved-network test.

WEP bytes now have explicit ownership in `WifiAuthMaterial`. The credential
loader validates and copies the WEP key before INI cleanup; the same loader is
used after saved-profile selection. Authentication copies retained bytes to its
pending key command, and the caller wipes material after TCP/IP seeding. Error,
cancel and terminal cleanup erase the retained buffer as well. No key bytes or
fingerprints are logged. A regression runs the real INI parser, preparation,
config erasure and auth handoff for every supported key size/slot, including a
second attempt with changed credentials. Existing command-sequence tests remain.
Hardware traffic with this correction passed on debug `e164b29ab060`: one login,
nine completed transfers including listings and a 561,636-byte file download,
738 host IP frames, zero target decryption errors and clean service teardown.
No further radio change was included. The INI remained unchanged; this validates
the credential-lifetime correction on the one WEP-128/open-system/slot 0/static-IP
setup. No independent download hash was supplied; other configurations and
reconnect remain unverified. [Result](../tests/hardware/WEP-KEY-LIFETIME-001-result.json).
