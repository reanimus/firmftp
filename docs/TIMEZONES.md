# Timezone selection and data

Settings → General → Timezone opens the offline map/search picker.
Tap the map to propose a nearby IANA representative location, or choose Search
and enter city/region words (for example `los angeles`). Search ignores ASCII
case and IANA underscores/slashes and requires every word to match. Selecting a
result returns to the map; **Use timezone** stages it. Save persists `timezone`,
then applies it to the header clock and FAT/FTP conversions. The RTC stays UTC.

The map uses Natural Earth's public-domain land geometry and IANA `zone.tab`
coordinates. It selects representative locations by wrapped screen distance, not
political/timezone boundaries. Search covers IANA names/aliases, not every city,
translated place name or address. Verify the displayed zone before confirming.
No geolocation, network requests or external SD assets are used.

D-pad navigation reaches Search, All zones, the map and footer controls. Press A
on the map to pan with the D-pad, A again to propose the location at the center,
or B to leave panning without changing the proposed zone. At 1× the D-pad moves
the cursor instead, since the full world is already visible. **− / +** select
1×, 2× or 4× zoom centered on the selected location (clamped at world edges).
Drag the map to pan; a drag does not select a city. Zoom limits disable the
corresponding button and the map displays the current scale. Search results scroll continuously; Up/Down keeps the selected row visible.
START submits keyboard text, B backspaces, and SELECT cancels back to the map.
All zones retains the region/subregion list, including non-geographic UTC zones;
Back at its root returns to the map. Cancel closes without staging an edit.

For Pacific time choose `America/Los_Angeles`. Header and FAT/FTP conversions
use the rules for the timestamp's date, including daylight-saving changes.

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

The fourth FIRM image occupies a bounded 2 MiB reservation at
`0x27C00000–0x27E00000`. Page-separated executable UI/vector code precedes
read-only timezone data, fonts and the map. The 122 MiB newlib heap ends at
`0x27C00000`; the guarded stack remains above the image. See
[memory ownership](ARCHITECTURE.md#memory-and-platform-ownership).

The verified IANA source archive also generates the bounded location table; the
native parser never trusts a separately editable coordinate cache. The SVG is
parsed/rasterized into a RGB565 cache at the selected zoom, once per visit or
zoom change, and freed on close. The maximum 4× cache is 1152×576 (1,327,104
pixel bytes); panning and marker changes reuse it without rerendering the SVG. SVG animation and
ThorVG's separate SVG/Lottie loaders remain disabled. The operator reports the
debug picker working nicely, establishing scoped interactive HARDWARE_PASS.
Timing measurements, original-model coverage, cold-launch/shutdown scope and
release-variant hardware validation remain unconfirmed.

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
