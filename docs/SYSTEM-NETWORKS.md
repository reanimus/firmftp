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
and saved MTU are not applied; the FTP service needs no DNS/proxy client and keeps
its normal MTU. Nintendo DS compatibility slots and Nintendo Zone are not read.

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

Scoped debug/release hardware coverage uses three visible, ordinary NAND profiles with
Open in slot 1, WPA1/AES in slot 2 and WPA2/AES in slot 3, all using DHCP. The
protected profiles use different passwords. Cold startup selected slot 3;
stronger-AP removal recovered through slots 2 and 1. Deliberate WPA2 AP key
mismatches recovered through unfailed WPA and Open profiles, and restoring the
correct key with WPA2 as the sole candidate allowed it to retry successfully.
AP logs, console selections and hash-verified FTP reads agree. Same-tier signal coverage and its limits are described below; see also
[release coverage](RELEASE.md).

Separate debug/release cold-launch checks on New 3DS XL passed saved WEP-128 in slot 2
between WPA2/AES slot 3 and Open slot 1. Removing the active AP selected WPA2 →
WEP → Open; restoring WPA2 and removing Open returned to WPA2. WEP used key slot
0, open-system authentication and DHCP. AP/console logs agree with verified FTP
reads and clean teardown/shutdown. Direct WPA-versus-WEP ranking remains unverified.

A combined release cold-launch check on the same hardware passed with all three
WPA2/WEP/Open APs hidden, fallback through each tier, and hidden-to-visible WPA2
recovery. With Open absent and both protected AP keys deliberately wrong, console
logs confirmed WPA2 authentication failure → WEP DHCP timeout → WPA2 failure →
WEP timeout, exercising least-recently-failed rotation. Restored Open took priority
over both failed profiles. Each protected profile then retried successfully as
the sole candidate after its key was corrected. Verified reads, manual/exit
diagnostics and clean teardown/shutdown passed. This covers two failed profiles
and those hidden modes, not every security combination or an all-profile-failure
stress test.

A release cold launch with three visible WPA2/AES profiles passed saved static
IPv4 in slot 2 and recovery between that profile and DHCP profiles in slots 1
and 3. Console slot/mode/address records agree with AP station checks and verified
downloads; all attempts served and cleaned up without storage errors. Manual/exit
diagnostics and shutdown were logged, and homebrew FTPd was reachable afterward.
The initial signal snapshot did not identify competing saved profiles, so it
does not establish strongest-signal selection or exact-tie behavior.

DEBUG logs now summarize each scan using slot/record identifiers, security mode,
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

Scoped release hardware coverage on New 3DS XL confirms stronger-profile
selection in both directions. Two cold launches near different APs produced
opposite measured peak-RSSI orderings between two eligible, unfailed WPA2/AES
profiles; each selected the stronger profile, including a later slot winning.
FTP readiness and clean teardown/shutdown were logged. A separate controlled
recovery check with verified reads also observed one equal-reported-RSSI
earlier-slot tie and clean retries after empty scans. This validates the observed
selections and diagnostic reset behavior, not exhaustive RF conditions or reliable
Pi transmit-power control. Full ordering permutations retain synthetic coverage.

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

Logs contain only counts, selected slot, IP mode and result; no SSID, BSSID, key,
proxy credential, ID0 or raw save bytes. The ordinary ready log still shows the
assigned IP address. Raw exception stack dumps remain sensitive, as documented.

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
