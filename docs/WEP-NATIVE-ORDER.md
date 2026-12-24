# Native NWM WEP key ordering

A console-derived decrypted NWM CXI was inspected locally, using the bounded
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
(pairwise cipher). The resulting ordering rule is:

- **Shared-key authentication:** keys precede CONNECT, so they can encrypt the
  authentication challenge.
- **Open-system authentication:** install keys after the association event,
  before allowing IP traffic.

Calico's WEP path always requests shared-key authentication, so its unconditional
pre-CONNECT installation does not establish the correct ordering for our
open-system mode.

## Credential and key ownership

Only the selected configured key is submitted, with GROUP|TX usage in its slot.
Empty slots are omitted; no filler keys are generated. Native NWM's static key
installer uses NO_SYNC, so WEP omits the barriers used for WPA key transitions.
Shared-key authentication installs before CONNECT; open-system authentication
installs after association. Failed submission prevents IP startup. The best-effort
data stream is established for both paths.

`WifiAuthMaterial` owns the validated key after configuration parsing. INI buffers
may be erased before delayed association, so authentication must never borrow
`settings.wep_key` after that cleanup. Explicit and saved-network selection use
the same material loader. Authentication copies material into its pending command;
the caller wipes retained material after the handoff and TCP/IP seeding. Error,
cancel and terminal cleanup erase it too. No key bytes or fingerprints are logged.

A completed association/key command does not prove decryption works. In particular,
static IP can reach service-ready state without receiving any useful traffic.
[Support limits](RELEASE.md) distinguish tested WEP configuration from other modes.

## Optional target statistics

Connected sessions with the known NWM profile may request WMI GET_STATISTICS (`0x10`) at most every five seconds,
without waiting for credits or interrupting queued authentication actions. A
reply is expected within one second. A missing reply is retried: one miss keeps
the five-second interval, and each further consecutive miss doubles the pause up
to five minutes, so a lost reply cannot end signal reporting for the connection.
A reply that arrives after its deadline is still used until the next request is
sent, which covers one queued behind a long application stall. Rejected commands
or unsupported layouts disable sampling for that connection attempt. None of
these fails networking. DEBUG snapshots/exit diagnostics
report cumulative counters, including timeouts, consecutive misses and late
replies, and the last raw beacon RSSI plus cached signal
validity/timestamp; no periodic log output is required. Sampling was originally
used for WEP diagnostics and also supplies the UI signal indicator in other
security modes.

The inspected NWM dispatcher at `0x13540e` rounds the response length to four
bytes and checks `0xd8`; its consumer at `0x12f5c6` reads the final field at `0xd4`.
The decoder accepts `0xd5..0xd8` bytes, using the middle SDK layout in the
[GBATEK statistics table](https://problemkaputt.de/gbatek.htm#dsiatheroswifiwmistatisticsfunction).
The no-body request builder at `0x135a04` sends NO_SYNC at `0x135a18`.
Interval values accumulate into saturating totals; a missing response is not zero
errors, and target counters do not prove delivery to lwIP or the AP.

| Body offset | Counter |
| --- | --- |
| `0x0c` | TX packets |
| `0x54` | TX failures |
| `0x58` | TX retries |
| `0x64` | RX packets |
| `0x88` | RX errors |
| `0x8c` | RX CRC errors |
| `0x90` | RX key-cache misses |
| `0x94` | RX decryption errors |

The signed little-endian 16-bit average beacon RSSI at `0xcc` also feeds the
UI. Only associated samples in -127..-1 dBm update its freshness timestamp.
Invalid/zero values do not refresh a previous reading. The raw last-report value
remains available in DEBUG diagnostics even when it is unsuitable for display.
