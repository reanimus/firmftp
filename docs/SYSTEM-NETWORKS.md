# Saved system networks

SOURCE_REVIEWED / HOST_TESTED. SYSTEM-NETWORK-001 is a scoped HARDWARE_PASS on
3DS XL / Luma3DS 13.4, build `4dc2e5b0d5e7`: one NAND profile, paired DHCP despite
retained INI static settings, FTP browsing and a completed download. Explicit-SSID
bypass also passed SYSTEM-NETWORK-002 on the same build. Multiple saved networks, alternate flag
encodings and saved static addressing remain unverified.
[Sanitized result](../tests/hardware/SYSTEM-NETWORK-001-result.json). The latest
[debug recovery](../tests/hardware/REVIEW-VALIDATION-001-result.json) and
[release NAND](../tests/hardware/REVIEW-RELEASE-001-result.json) runs also passed
single-profile saved WPA2/DHCP loading on build input `ac6ba6670f88`.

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

The CFG file contains blocks 0x00080000–0x00080002, each 0xC00 bytes. The reader
checks the slot CRC16/ARC (polynomial 0xA001, initial zero, bytes 4–0x413), then
examines the records at offsets 4 and 0xAC. It accepts documented enabled flags
0/1 and record indices 0/1 conservatively; these fields are incompletely described
by the source documentation. The first hardware check accepted one record on
the documented console; other encodings/layouts remain unverified.
A record must have a 1–32-byte SSID and security value 1–7. Types 4–7
(WPA/WPA2-PSK with TKIP/AES) require a nonzero cached 32-byte PMK. Types 1–3
(WEP-64/128/152) use 5/13/16 raw key bytes at network offset 0x68; the remaining
bytes in that 32-byte field must be zero. Leading/embedded zeros are key bytes,
not terminators. The saved text at 0x28 is not needed or retained.

A controlled operator-created WEP-128 profile confirmed 26 ASCII hex characters
at 0x28, the corresponding 13 raw bytes at 0x68 and zero padding. Metadata bytes
0x26–0x27 were zero. This is format evidence, not a physical WEP connection pass;
WEP-64/152 lengths follow the documented type enumeration and remain untested.
No saved auth/key-slot field is established, so saved WEP uses application defaults
(slot 0, open-system auth). Use an explicit INI for shared auth or another slot. An unsupported mode, missing cached key, invalid slot checksum or invalid manual
IP configuration is skipped. An unused slot is normal. Zero usable profiles stops
with a visible error rather than falling back to an open network or stale INI key.

The auto-IP byte at slot offset 0x340 selects DHCP; manual address, gateway and
mask come from offsets 0x344, 0x348 and 0x34C. Manual addressing uses the same
validation and address-conflict checking as explicit INI settings. DNS, HTTP proxy
and saved MTU are not applied; the FTP service needs no DNS/proxy client and keeps
its normal MTU. Nintendo DS compatibility slots and Nintendo Zone are not read.

Every scan feeds each eligible profile through the existing production
explicit WPA/WPA2 cipher, PSK, BSSID, channel and WPA/RSN/PMF filters. Highest RSSI wins; equal RSSI
prefers earlier slot/record order, irrespective of scan event order. Its PMK and
IP configuration are then selected together, and fresh on-device entropy is
obtained before authentication. There is no fallback to an unconfigured network,
unsupported cipher or INI addressing. Only the strongest compatible candidate is
attempted per scan; wrong saved credentials may repeatedly select that AP.
Hidden SSIDs that do not appear in the existing passive scan are not discovered.

Recoverable association/authentication/IP/link failures continue normal rescanning.
The cached profiles are reused during rescans and reloaded on a full radio restart;
Nintendo's settings service cannot modify them while this FIRM is running. The
current INI is reread on recovery; an explicit SSID clears the system cache and
uses only that configuration. Any new connection invalidates old sessions and
relocks FTP writes through the existing cleanup path.

## Evidence and error codes

Synthetic host tests exercise both partition layouts, active table/copy selection,
DPFS bitmap byte order, fragmented and contiguous allocations, hash corruption,
truncation, invalid filesystem metadata, cancellation, profile CRC/security/IP
validation, second records, RSSI tie order, native IPC errors/allocation failure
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
