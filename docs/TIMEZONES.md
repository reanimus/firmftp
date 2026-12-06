# Timezone selection and data

Settings → General → Timezone browses the IANA region/subregion/city hierarchy.
Each level is a continuous touch-scrollable list. Up/Down moves through entries
and automatically brings the focused row into view; Back stays at the bottom.
B goes up one level and restores the parent row; at the root it cancels.
Selecting a file stages its name;
Save persists `timezone`, then restart to apply it. For Pacific time choose
`America/Los_Angeles`. The header clock and FAT/FTP conversions use the rules for
the timestamp's date, including daylight-saving changes.

An empty name preserves the legacy fixed `timezone_offset_minutes`, default UTC.
An explicit name must exist in the compiled catalogue and its embedded TZif
data must validate. Failure stops startup with `FAIL TIMEZONE`, without silently using
another zone. The RTC remains UTC and is never adjusted by timezone selection.
Monotonic deadlines are independent of wall time.

## Build and installation

`config/tzdb.json` pins IANA's code/data archive hashes and the compiled output
inventory hash. `tools/timezone_data.py` fetches missing inputs at build time,
checks them, builds upstream `zic` with the host C compiler, and verifies its
output. Sources, the host compiler executable, generated catalogue and TZif files
stay under ignored `build/tzdb/`; no database is embedded in Git. An already
verified cache needs no network. Downloads never select a floating latest version.

The FIRM embeds the filename catalogue and deduplicated TZif bytes/index. Aliases
with identical data share one range. The pinned database has 597 names and 323
unique TZif blobs: 336,744 data bytes plus a 4,776-byte index, padded to a
512-byte FIRM boundary. No compression, runtime copying or SD reads are needed.
The existing bounded parser validates the selected view directly in memory.

The fourth FIRM load section places the database at `0x27F00000`, with a
512 KiB shared bound for timezone data and immutable Montserrat font tables
(`.fcram_rodata`). The timezone component remains about 334 KiB; font data uses
about 71 KiB. The newlib heap ends there, leaving 125 MiB, and the remaining
upper FCRAM is left unused. This is outside startup-cleared workspace/BSS and
Luma's staging/chainloader memory. Linker and ELF/FIRM checks enforce the region,
initialization, read-only ELF permissions and heap separation. See
[memory ownership](ARCHITECTURE.md#memory-and-platform-ownership).

Timezone data ships only inside the FIRM; updating it means installing a new
build. Packaging still includes IANA's license and the catalogue for host config
validation, but no SD zoneinfo tree. Deployment preserves old SD copies for
rollback; this firmware never reads or overrides its embedded data with them.

Upstream `zic -b slim -r @0/@4354819200 -R @4354819200` emits explicit transitions
through the supported 1970–2107 interval, with an exclusive 2108 boundary. This
matches the application's calendar/FAT horizon and avoids a second implementation
of recurring POSIX footer rules on the console. The reader accepts only this
bounded profile: TZif v2+, no leap corrections, ordered 64-bit transitions,
validated type/string/flag tables, complete coverage and an empty footer. Generic
system zoneinfo files with unexpanded future rules are not interchangeable.

## FAT limitations

FAT records local date/time at two-second resolution, with no zone or fold bit.
During a repeated autumn hour, reads choose the earlier UTC occurrence. A local
time skipped by a forward transition is reported unknown; it is not shifted to an
invented timestamp. Unspecified historical intervals likewise stay unknown.
Changing timezone reinterprets existing FAT values and does not rewrite them.
MFMT and writes convert from UTC using the selected date's actual offset; FAT
cannot retain which occurrence of an ambiguous local hour was originally intended.

## Validation and maintenance

Host checks parse all packaged zones, compare sampled dates through 2107 against
Python's independent ZoneInfo reader, and exercise DST folds/gaps, invalid data,
truncation, mutation fuzzing and native read/close failures. These are not hardware
validation. A database update changes the pin, output hash and catalogue together;
run both native builds, the full host suite and package verification.

Primary references: [IANA tzdb](https://www.iana.org/time-zones),
[2026f release](https://www.iana.org/time-zones/releases/2026f), and
[RFC 9636](https://www.rfc-editor.org/rfc/rfc9636).

Saving a named timezone writes its IANA identifier and removes
`timezone_offset_minutes`. Offset-only configurations retain their fixed offset
until a zone is selected; a region cannot be inferred from an offset alone.
