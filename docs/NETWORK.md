# Network integration

The ARM11 application loop owns radio polling, security, lwIP input/timers/raw
callbacks and UI. ARM9 owns storage. lwIP runs with `NO_SYS=1`; no sockets/netconn,
thread emulation or fake locks are used. The pinned source and license are in
[references](REFERENCES.md); allocation limits are defined by `include/lwipopts.h`
and `include/net_ip.h`.

## Frame conversion and ownership

The NWM profile uses a two-byte WMI control/data header. Data conversion validates
the envelope before sampling its signed receive RSSI byte for the UI. The data
header layout is pinned by Calico's [Ar6kWmiDataHdr](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/include/calico/dev/ar6k/wmi.h).
The known native profile also supplies average beacon RSSI through bounded
five-second statistics requests, so the display does not depend on FTP traffic;
see [target telemetry](WEP-NATIVE-ORDER.md#optional-target-statistics).
Zero/out-of-range signal values are unavailable, not full strength. Signal samples
do not change authentication, selection or reconnect decisions. Data conversion validates
the 802.3 extent and LLC/SNAP header before dispatching EAPOL to the supplicant or
IPv4/ARP to lwIP. Minimum-frame zero padding is accepted only within its defined
bound; malformed extents/padding fail. Unsupported LLC/OUI or EtherType traffic
is counted and discarded without satisfying association, authentication or IP
readiness. No alternate envelope is guessed from a failed parse.

IP receive copies a bounded Ethernet frame into a pbuf and transfers ownership to
`ethernet_input` on success; failure frees it. Output callbacks copy pbuf chains
into a fixed queue and return backpressure when full. They never perform radio,
filesystem or UI work. The application borrows the queue head until synchronous
SDIO submission completes. Nested RX may append but cannot remove that head.
Queued, submitted, discarded and TCP-acknowledged bytes are distinct counters.

Native mailbox transfer sizing includes the entire NWM/802.3/SNAP envelope and
HTC padding. Scratch buffers accommodate the full rounded transfer; Ethernet
MTU is not itself a bound on the radio envelope. Keep buffer sizes and both
conversion directions in agreement when changing MTU or transport framing.

## IP readiness and recovery

DHCP or explicit static IPv4 is selected from the active profile. Saved-system
profiles pair their own address settings with credentials; explicit INI IP fields
are ignored when using saved networks. DHCP failure never silently selects static
addressing. Address-conflict detection precedes serving. Readiness requires an
up/link interface and a usable current address.

`sys_check_timeouts` runs in application context from monotonic time. Link loss or
address change closes old FTP sessions/listeners and drains accepted storage work.
Teardown stops output, DHCP/ACD and owned TCP state, brings down/removes the netif
and clears stale addresses/queues. It does not promise DHCP release delivery.
Recoverable failures rescan until cancellation; individual operations keep finite
deadlines. [Architecture](ARCHITECTURE.md) describes the lifecycle and ownership.

### Idle uplink announcement

After ten seconds without a submitted Ethernet frame, a ready interface with an
empty TX queue asks pinned lwIP's `etharp_gratuitous()` to queue one broadcast ARP
request for its own IPv4 address. This ordinary uplink packet gives an AP that
forgot the station during a brief restart an opportunity to reject its stale
association. It uses the existing frame conversion, encryption, key barriers,
credit handling and submission path; firmware idle keepalive remains disabled.

DHCP/static address checking must finish first. Normal transmitted traffic
postpones the announcement; receive-only broadcast traffic does not. Pending
output suppresses it, and allocation failures are retried no sooner than ten
seconds later. Start/readiness/address changes reset the interval; stop discards
pending output. Monotonic unsigned elapsed time handles the 32-bit timer wrap.
No additional timers, sockets, persistent packets or queues are allocated.

This is best effort, not a link-loss detector: no gateway or reply is required,
and silence or allocation failure never expires service or clears IP readiness.
Recovery still requires the existing radio/IP failure evidence. DEBUG snapshots
include `idle_arp_queued` and `idle_arp_failed`; queued does not establish radio
transmission or AP receipt. There are no periodic console messages.

Host coverage checks the actual lwIP frame, DHCP and gateway-free static modes,
idle timing, queued output, receive-only traffic, exhausted heap, stop/restart and
clock wrap. A scoped New 3DS XL/Pi hidden-to-visible restart passed association,
DHCP and a fresh FTP download/hash check. Console diagnostics confirmed a
disconnect/rescan without a full radio restart, a later group-key update and
clean shutdown teardown. Ethernet capture confirmed idle ARP
announcements before restart and at approximately ten-second intervals after
recovery. The USB monitor did not establish test-AP reception despite a known
transfer, so the triggering wireless exchange remains unverified. This does not
establish repeatability. The separate visible-to-hidden target assertion is
addressed by the [implicit-stream lifetime correction](RADIO.md#implicit-best-effort-stream-lifetime).

## Authentication and entropy

[Upstream wpa_supplicant](WPA-SUPPLICANT.md) owns WPA key negotiation. IP cannot
start merely because association or the upstream completed state was reported:
queued key operations and required barriers must complete. WEP uses its separate
firmware-authentication path and retained credential material. Explicitly saved
Open profiles require no keys/handshake; association permits IP traffic, and
unsolicited EAPOL is ignored. They still obtain fresh device entropy for TCP/IP.

ARM11 obtains console PRNG samples from ARM9 through bounded IPC.
[PSA cryptography](CRYPTO.md) supplies conditioned TCP/IP seed material and
independent supplicant random bytes; there is no clock-only seed or host
nonce fallback. Hardware entropy quality has not been measured. lwIP's timing/XID
seed is derived separately from private security material. TCP sequence-number
seeding must not expose the long-term PMK. See [ownership](ARCHITECTURE.md) and
[cryptographic provenance](REFERENCES.md).

## Memory diagnostic protocol

The optional `mode=memory` diagnostic isolates network traffic from SD storage.
Its historical wire magic remains unchanged for client compatibility. It is a
finite diagnostic, independent of the normal FTP service lifetime.

The diagnostic uses TCP port 50003 and one accepted session on a trusted LAN.
It exposes no filesystem command or arbitrary echo. Target and host tests share
the production codec; the client independently checks hashes with Python hashlib.
Integers are little-endian 32-bit values unless otherwise specified.

| Message | Layout |
| --- | --- |
| Greeting (16 bytes) | `FFM3RDY1`, maximum block length 4096, minimum duration 600000 ms |
| Block header (48 bytes) | Eight-byte magic, sequence, length, 32-byte SHA-256 |
| Client block | `FFM3BLK1` header followed by 1–4096 deterministic bytes |
| Reply | `FFM3ACK1` header with the same sequence/length/hash and checked data |
| Client completion | `FFM3END1`, completed block count, total bytes and aggregate hash; no body |
| Target completion | `FFM3DONE`, echoed completion fields |

Block byte `offset` for `sequence` is
`((offset * 73 + 19) ^ (sequence * 29) ^ (offset >> 8)) & 255`.
Sequence starts at zero and increases exactly. One block is outstanding at a
time; lengths, pattern and hashes are checked. The console rejects completion
before ten minutes, zero blocks, mismatches and trailing input. Limits of 1 GiB
and 262144 blocks bound accounting. Short and nonaligned final blocks are allowed.

The client half-closes and waits for EOF; the console waits for application bytes
to be TCP-acknowledged, peer FIN and closure. Received, consumed, queued,
acknowledged and validated payload counters are distinct from filesystem writes.

Use `tools/memory_client.py --help` for the host workflow. Codec and actual-lwIP
host tests cover fragmented input, malformed lengths/hashes, backpressure, closure
and fake-clock deadlines. They do not establish physical radio throughput.

## Protocol references

Calico's pinned [WMI definitions](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/include/calico/dev/ar6k/wmi.h)
and the active native path in the [Android3DS Linux patch](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/patches/linux.diff)
provide framing/layout references. [RFC 1042](https://www.rfc-editor.org/rfc/rfc1042)
describes Ethernet/LLC encapsulation. The pinned lwIP implementation supplies
IPv4, ARP, DHCP, ACD, ICMP and TCP. Donor thread/BIOS/OS assumptions are not imported.

## Local network discovery

The optional IPv4 mDNS responder resolves `<mdns_hostname>.local` and publishes
`<mdns_hostname>._ftp._tcp.local` through DNS-SD, with the configured FTP control
port. `mdns_hostname` defaults to `firmftp`; empty disables both forms of
discovery. One ASCII DNS label (1–63 letters/digits/hyphens, no leading/trailing
hyphen) is accepted. It is independent of the SSID/IP source. Memory-test mode
has no FTP listener and does not advertise an FTP service.

The implementation uses the pinned lwIP responder, its name probes and rate
limits, and IPv4 multicast group `224.0.0.251:5353` with IGMP membership. It starts
only after IP readiness and successful FTP bind/listen. Stopping FTP, losing
IP/link or changing address removes the registration. Recovery registers the
current name/port against the newly usable address. A probing conflict disables
discovery for that attempt and warns; choose a unique configured name. It does
not silently rename the host or stop FTP access by IP. This is local-link name
resolution, not a general DNS resolver, router DNS registration or Internet DNS.

Everything runs in the ARM11 application context. The one global responder UDP
PCB/client-data slot is initialized lazily once and retained for the boot; this
is an intentional fixed resource, not a per-reconnect leak. Per-interface host,
service, retained-query pbufs and timeout records are released on withdrawal.
Conflict callbacks only record state; cleanup waits until lwIP returns. The local
patch frees retained truncated-question chains and cancels their timeouts before
interface removal. Response/rate-limit timer cleanup comes from pinned upstream
lwIP. The patch preserves unrelated donor layout.

Limits are one service, four retained truncated-query/known-answer packets,
512-byte outgoing DNS payloads, three total UDP PCBs and 24 timeout records. The
existing four-frame TX queue supplies backpressure; no packet handling performs
filesystem I/O. The responder requires no cryptographic randomness: its jitter
uses the existing separate noncryptographic generator. IP/hardware deadlines
remain independent of the RTC.

The pinned responder does not send TTL-zero goodbye records or NSEC negative
answers. Clients may retain cached records after shutdown until TTL expiry
(host and service-instance records use 120 seconds; the service-type enumeration
PTR uses 4500 seconds).
Old cached entries are not proof that FTP is listening. AP/client isolation,
multicast filtering and VLAN boundaries can prevent discovery. The hardware
handoff must verify multicast reception through the real radio/AP; no speculative
radio register/filter changes are made on the strength of host tests.

On macOS, while the console is serving:

```sh
dns-sd -G v4 firmftp.local
dns-sd -B _ftp._tcp local.
dns-sd -L firmftp _ftp._tcp local.
```

Each command continues watching until Ctrl-C. Resolve should show the console's
current IPv4 address; browse/lookup should show the configured instance, target
and port. Use the hostname and port in Transmit as an ordinary FTP connection.
These commands do not supply or expose FTP credentials. Replace `firmftp` with
the configured label when testing a different name.

The actual responder is exercised by `tests/host/test_mdns.c` with synthetic
Ethernet/IPv4 DNS queries: A/SRV/PTR behavior, configured ports, DHCP/static
reconnect, clock rollover, name conflicts, pending timer/TC cleanup, allocation
failure, FTP listener/address-change lifecycle and malformed datagrams. This is
host evidence. Initial macOS hostname resolution, FTP service browsing and lookup
of the advertised target/port/TXT path have a `HARDWARE_PASS` on the documented
console/AP. Transmit connection and download using the hostname also passed.
Physical network-loss recovery and custom-name/conflict behavior have not yet
been confirmed on hardware.


## Manual NTP clock sync

**Server → Sync time** opens a chooser; picking a time service starts one bounded
asynchronous operation using the pinned
lwIP SNTP client. `source/network/net_time.c` owns DNS lookup, request matching,
result capture and cancellation. Main applies a successful UTC result through
`clock_native_set_utc()` only after callbacks return, verifies the hardware
readback, then immediately refreshes the shared FAT clock. No RTC write occurs in
an IRQ, DNS or UDP callback. Monotonic deadlines, uptime and log timestamps do not
change. Nintendo's saved OS clock offset is neither read nor modified.

Two services are offered: Cloudflare (`time.cloudflare.com`) and the NTP Pool
(`firmftp.pool.ntp.org`, this project's registered vendor zone). Each is one load-balanced hostname,
resolved through lwIP's TTL-aware DNS cache; the client never pins an individual server IP. DHCP-provided DNS
servers replace the initial Cloudflare resolver fallback (`1.1.1.1`, `1.0.0.1`).
Static-IP configurations and DHCP offers without DNS retain that fallback.
Saved Nintendo DNS/proxy settings remain unused. Internet access and outbound
DNS/UDP 123 are needed; failure leaves FTP serving normally.

No synchronization runs automatically at boot, reconnect or in the background.
Each action has a 20-second monotonic deadline covering DNS and NTP, with no
automatic NTP retransmission. Attempts are at least one minute apart, whichever
service is asked. A matching
Kiss-of-Death reply stops the transaction and blocks that service for an hour;
the other remains usable after the ordinary minute.
Shutdown/address loss cancels even a received-but-unapplied result. Uncancellable
DNS callbacks carry generation tokens; stale callbacks cannot restart SNTP or
set the clock. The DNS resolver can finish a bounded outstanding lookup after
cancellation; it holds no UI/RTC pointers. SNTP timers/PCB are removed after
callback return. The seven-PCB budget covers DHCP, mDNS, two DNS source ports,
SNTP and spare capacity; allocation failure is reported, not asserted.

`patches/lwip-sntp-validation.patch` adds a validation hook before upstream reply
processing and makes its PCB allocation failure recoverable. The port requires
an exact 48-byte response, the selected source IP/UDP port, NTP version 3/4,
server mode, matching originate nonce, synchronized leap state, stratum 1–15,
nonzero receive/transmit timestamps, bounded server processing/dispersion and
at most three seconds elapsed since sending. Only matching replies can trigger
KoD handling. Era unfolding supports the RTC's unambiguous 2000–2099 range,
including 2036. The server transmit timestamp is rounded to whole seconds;
this is occasional clock setting, not a precision clock-discipline service.
Transport latency still limits accuracy. NTP is unauthenticated; there is no NTS.

Host tests use the real DNS, UDP and SNTP implementations with synthetic packets,
including each service's name in the DNS query, invalid/stale replies, KoD and
its per-service pause, resource pressure, late lookup cancellation,
link loss before application, era rollover and monotonic wrap. Native RTC tests
cover BCD encoding, readback, failure and immediate FAT cache publication.
Manual sync was HARDWARE_PASS on the release variant, based on operator
feedback, when NIST (`time.nist.gov`) was the only source. Both current
sources are HARDWARE_PASS on an Original 3DS XL debug build: its log shows the
clock synced from Cloudflare and, a minute later, from the vendor zone, each
within about a tenth of a second, with the time-sync code running from the
FCRAM image. The v1.5.0 release candidate, release variant, synced from the
vendor zone on the same console; Cloudflare has not been run on that variant. Reboot
persistence and network-failure behavior remain separately unconfirmed on
hardware.

Sources: [SNTP protocol and client behavior](https://www.rfc-editor.org/rfc/rfc4330),
[Cloudflare time service usage](https://developers.cloudflare.com/time-services/ntp/usage/),
[NTP Pool guidance for vendors](https://www.ntppool.org/en/vendors.html).
The pool asks clients to handle KoD and to query rarely; one manual request
with a one-minute pause is far below its suggested ceiling of a few an hour.
It also asks software, open-source projects included, to use a registered
vendor zone instead of the general `pool.ntp.org` names. This project's
approved zone is `firmftp.pool.ntp.org`: use only that name. It resolves as a
single hostname; the numbered `0`–`3` hosts some vendor zones have do not exist
for it. The pool is run by volunteers, and anyone with a suitable server can
[join it](https://www.ntppool.org/en/join.html).
