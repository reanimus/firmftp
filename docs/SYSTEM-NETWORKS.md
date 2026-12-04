# Saved system networks

An empty or omitted INI SSID selects the console's saved connections. A nonempty
`ssid` or `scan_ssid_hex` bypasses this reader entirely. The INI's Wi-Fi key and
all four IP settings are discarded in saved-network mode, regardless of order or
IP-value validity. Duplicate keys and malformed INI syntax still fail. The radio
firmware source is independent: SD overrides still work with NAND network settings.

## Read path and trust boundary

ARM9 reuses the existing private read-only CTRNAND mount and optional
`nand_keys_path` loader. `NWM_OPEN_CONFIG` opens only
`1:/data/<ID0>/sysdata/00010017/00000000`. Exactly one 32-hex ID0 directory must
exist; multiple candidates fail as ambiguous instead of selecting by directory
order. No arbitrary NAND path is accepted. Public FatFs mounts/FTP remain SD-only;
the private volume rejects writes/trim. NCCH decryption is unavailable while a
config save is open.

ARM11 reads at most 2 MiB in 16 KiB IPC chunks, reconstructs the active DPFS copies,
and extracts only the live root `/config` file (exactly 32 KiB). The parser accepts
DISA version 0x40000 with one or two partitions, DIFI/IVFC/DPFS descriptors,
internal or external IVFC level 4, and SAVE allocation chains with fragmented or
extended contiguous nodes. It follows live directory entries, not deleted records
or fixed physical file offsets. It validates lengths, ranges, finite chain budgets,
backlinks, active-table SHA-256 and every consumed IVFC block through its master
hash, including zero-padding of partial hash blocks. Unallocated blocks need not
have initialized hashes. It does not repair a save or try stale copies when the
selected copy is corrupt. Other archive versions/formats fail visibly.

This is integrity checking of a local console save, **not CMAC authentication**
or a full Nintendo save-service implementation. No movable.sed/CMAC secret is
loaded or exported. Reads are not accepted from network clients. The existing
NAND crypto/deadlines/cache ownership are unchanged. Cancellation drains an
accepted IPC command before freeing buffers; every path closes/unmounts NAND.
Temporary image/workspace/config memory is bounded to 4 MiB + 32 KiB and erased
before freeing. A fixed six-profile cache holds only SSID, PMK or WEP key, IP configuration
and slot/record indices; no proxy credentials or other system configuration are
retained. It is erased when selecting explicit settings or leaving service.

## Profile decoding and selection

System Settings exposes three connection slots, stored in CFG blocks
0x00080000–0x00080002, each 0xC00 bytes. Each block has a normal network record at
0x04 and a WPS-related second record at 0xAC. Those are not six independent UI
slots: ordinary manually configured connections use the first record. Both
records have documented enabled/use flags; the reader accepts either when enabled,
with a defensive capacity of six records. Their distinctness and simultaneous use
have not been established on hardware. Duplicate SSIDs use one directed probe.

The reader checks the slot CRC16/ARC (polynomial 0xA001, initial zero, bytes 4–0x413), then
examines the records at offsets 4 and 0xAC. It accepts documented enabled flags
0/1 and record indices 0/1 conservatively; these fields are incompletely described
by the source documentation. Loading three ordinary System Settings slots has
scoped debug/release hardware coverage on New 3DS XL; the WPS-related second-record
encoding and simultaneous use remain unverified.
A record must have a 1–32-byte SSID and security value 0–7. Type 0 is an explicitly
saved open network; any stale key/passphrase bytes in that record are ignored and not retained. Types 4–7
(WPA/WPA2-PSK with TKIP/AES) require a nonzero cached 32-byte PMK. Types 1–3
(WEP-64/128/152) use 5/13/16 raw key bytes at network offset 0x68; the remaining
bytes in that 32-byte field must be zero. Leading/embedded zeros are key bytes,
not terminators. The saved text at 0x28 is not needed or retained.

A controlled operator-created WEP-128 profile confirmed 26 ASCII hex characters
at 0x28, the corresponding 13 raw bytes at 0x68 and zero padding. Metadata bytes
0x26–0x27 were zero. A separate saved WEP-128 connection check passed with DHCP
and verified FTP reads; see the scoped coverage below. WEP-64/152 lengths follow
the documented type enumeration and remain untested.
No saved auth/key-slot field is established, so saved WEP uses application defaults
(slot 0, open-system auth). Use an explicit INI for shared auth or another slot. An unsupported mode, missing cached key, invalid slot checksum or invalid manual
IP configuration is skipped. An unused slot is normal. Zero usable profiles stops
with a visible error rather than joining an unconfigured network or reusing a stale INI key.

The auto-IP byte at slot offset 0x340 selects DHCP; manual address, gateway and
mask come from offsets 0x344, 0x348 and 0x34C. Manual addressing uses the same
validation and address-conflict checking as explicit INI settings. DNS, HTTP proxy
and saved MTU are not applied; NTP uses DHCP DNS or its public-resolver fallback,
and the interface keeps its normal MTU. Nintendo DS compatibility slots and Nintendo Zone are not read.

Every scan feeds each eligible profile through the existing production
explicit WPA/WPA2 cipher, PSK, BSSID, channel and WPA/RSN/PMF filters. Unfailed
profiles rank by protocol first: WPA2, then WPA, then WEP, then Open. Signal
strength breaks ties within a protocol tier (AES and TKIP share their generation's tier), then
earlier slot/record order breaks equal signal strength, independent of scan event
order. Open-network connections require a saved type-0 record and a matching
SSID with the privacy bit clear and no WPA/RSN IE. They are never inferred from
a protected profile or an unconfigured beacon. The existing INFO connection log
identifies the chosen mode as Open.

For open profiles, CONNECT requests open authentication and no encryption
(pairwise/group cipher 1, zero key lengths, following the [pinned Calico WMI
layout](https://github.com/devkitPro/calico/blob/81b75e314d57ed1784545e28554e567f26f572f1/include/calico/dev/ar6k/wmi.h)). The best-effort data stream is created before association; the WPA/RSN
application IE is cleared. No keys are installed and no WPA handshake runs.
IP traffic begins only after association; unsolicited EAPOL is discarded. Fresh
device entropy is still required for TCP/IP seeding. No key or authenticated-WPA
success is synthesized. Open association/DHCP/static-IP paths have host coverage.
Saved Open association, DHCP and verified FTP reads passed on New 3DS XL with a
Pi USB AP during the debug/release three-profile fallback checks. Saved static IP
has separate WPA2 release coverage below; Open with static IP remains unverified.

A recoverable association, authentication or IP failure before reaching FTP-ready
moves the selected profile behind every unfailed profile, regardless of security
or signal strength. Failed profiles retry in least-recently-failed order, avoiding
starvation when all visible candidates have failed. An absent profile cannot
block visible candidates. Even a sole failed profile remains eligible on every
scan; there is no permanent blacklist or total retry deadline. Reaching service
clears that profile's failure status. Later loss of an established connection,
local cancellation and transport/platform errors do not penalize it. Existing
retry delays and the TKIP MIC hold remain in force.

Only one compatible candidate is attempted per scan. Its credential and IP
configuration are selected together, with fresh device entropy before connecting.
There is no fallback to an unconfigured network, unsupported cipher or INI address.
Hidden SSIDs are discovered through directed probes for the configured names;
visible beacons and directed responses share the same ranking and security checks.
See [scan lifecycle](RADIO.md#scanning-and-parser-rules).

Recoverable association/authentication/IP/link failures continue normal rescanning.
The cached profiles and bounded failure order survive rescans and full radio
restarts; Nintendo's settings service cannot modify them while this FIRM is running. The
current INI is reread on recovery; an explicit SSID clears the system cache and
uses only that configuration. Any new connection invalidates old sessions and
relocks FTP writes through the existing cleanup path.

## Scan diagnostics

DEBUG logs summarize each scan using slot/record identifiers, security mode,
failure rank, eligible observation count, peak eligible RSSI and selected status.
The bounded summary is emitted before credentials and failure history change;
it includes candidates that lost selection, but no SSIDs, BSSIDs or keys. Peaks
use the actual selection parser's eligibility checks and reset on every attempt.
An eligible count of zero means no compatible observation, not a zero-dBm signal.
An error result marks an unsuccessful or partial scan and must not be treated as
an exhaustive comparison. These diagnostics exist in both build variants, follow
normal sink filters, and do not change selection or produce per-beacon messages.
Hardware ranking validation should compare peaks for unfailed profiles of the
same security tier, then reverse their measured strengths and repeat a fresh
scan. Merely changing AP power while connected does not trigger roaming.

## Hardware coverage

These are scoped cold-launch checks on New 3DS XL using ordinary NAND connection
slots and the current dependency selection. AP observations and console logs
support the recorded choices; transfer checkpoints used hash-verified downloads.
Manual/exit diagnostics and clean teardown/shutdown were logged. Normal boot is
not inferred merely from homebrew FTPd being reachable afterward.

| Behavior | Hardware coverage |
| --- | --- |
| Security preference and distinct credentials | Debug/release visible WPA2/AES, WPA1/AES and Open profiles, with different protected passwords and DHCP. WPA2 in a later slot won; AP loss selected the next available security tier. |
| Saved WEP | Debug/release WPA2/WEP/Open fallback and recovery. WEP-128 used open-system authentication, key slot 0 and DHCP. |
| Failed-profile fallback | Debug/release wrong-key WPA2 demotion below unfailed WPA/Open; the sole failed profile retried successfully after key restoration. |
| Hidden networks and multiple failures | Release hidden WPA2/WEP/Open fallback and hidden-to-visible recovery. Two wrong-key profiles alternated WPA2 authentication failure and WEP DHCP timeout; restored Open took priority, and each corrected protected profile recovered as the sole candidate. |
| Paired IP configuration | Release saved WPA2 static IPv4 and recovery to/from two DHCP profiles, with matching slot/mode/address observations and verified reads. |
| Signal ranking | Release cold launches near two different WPA2 APs reversed measured peak RSSI; both eligible, unfailed profiles were observed and the stronger won each time, including the later slot. These two launches checked FTP readiness and clean shutdown, not additional transfers. |
| Ties and empty scans | A separate release recovery/read check observed one equal-reported-RSSI earlier-slot tie and clean retries after empty scans. |

Direct WPA-versus-WEP ranking, hidden WPA1 or TKIP profiles, explicit-INI hidden profiles,
Open with static IP, WEP-64/152/shared authentication/other key slots and WPS-related
secondary records remain unverified on hardware. Full ordering permutations have
synthetic coverage. The location-based signal test does not establish reliable
Pi transmit-power control or exhaustive RF behavior. See [release limits](RELEASE.md).

## Validation and error codes

Synthetic host tests exercise both partition layouts, active table/copy selection,
DPFS bitmap byte order, fragmented and contiguous allocations, hash corruption,
truncation, invalid filesystem metadata, cancellation, profile CRC/security/IP
validation, second records, security/RSSI/slot priority, repeated failed-profile
rotation, success reset, sole/absent candidates, native IPC errors/allocation failure
and complete temporary-memory erasure. Existing protocol tests remain in use.
These tests do not prove actual eMMC/save layout compatibility.

`FAIL SYSTEM NETWORKS` retains a numeric error:

| Result | Meaning |
| --- | --- |
| 300–322 | Existing NAND/key/filesystem/IPC loader errors; see `NwmError` |
| 400 | Unsupported/malformed DISA, SAVE or CFG layout |
| 401 | Active table or consumed IVFC block hash mismatch |
| 402 | Cancelled while parsing |
| 403 | No live root `/config` file |
| 404 | No enabled, valid, supported saved network records |

Network-loading logs report counts, selected slot, IP mode and result. DEBUG scan
summaries additionally report security, failure rank and eligible RSSI observations.
Neither includes SSIDs, BSSIDs, keys, proxy credentials, ID0 or raw save bytes.
The ordinary ready log still shows the assigned IP address. Raw exception stack dumps remain sensitive, as documented.

## Sources

- [3dbrew Config Savegame, revision 23867](https://www.3dbrew.org/w/index.php?title=Config_Savegame&oldid=23867): CFG block table, Wi-Fi record offsets, flags, CRC and paired IP fields.
- [3dbrew System SaveData](https://www.3dbrew.org/wiki/System_SaveData): fixed system save ID/path.
- [3dbrew Nintendo Zone](https://www.3dbrew.org/w/index.php?title=Nintendo_Zone&oldid=20146): security enum (also checked against libctru `acSecurityMode`).
- GodMode9 [DISA/DPFS/IVFC](https://github.com/d0k3/GodMode9/blob/f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2/arm9/source/game/disadiff.c), [SAVE](https://github.com/d0k3/GodMode9/blob/f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2/arm9/source/game/saveexsv.c), and [IFAT layout](https://github.com/d0k3/GodMode9/blob/f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2/arm9/source/game/ifat_common.h): pinned format/algorithm reference. New bounded read-only parser; no GM9 virtual drive/write APIs imported. GPL-compatible source provenance, with the existing [GM9 notice](../licenses/godmode9.txt).

## Configuration boundary regressions

Saved profiles are decoded directly from bounded CFG blocks, without the INI
parser's intermediate text buffers. Host tests populate all six records with
32-byte SSIDs and check slot/record identity, type-defined WEP lengths and paired
static addressing. An all-zero WEP key is a valid binary key, not an empty slot;
enabled flags and the security type determine whether a record is present.
Nonzero bytes beyond the type-defined WEP key remain an unsupported encoding.
The plaintext field is not used in place of the decoded key.

The native-reader harness checks minimum/maximum save sizes, alignment rounding,
short final IPC reads, rejection before allocation outside the bounds, and wiping
of the entire temporary allocation before release. Its NAND and save-decoder
boundaries are shimmed; these checks do not establish additional hardware support.
