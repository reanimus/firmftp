# firmftp v1.3.0

## Installation from earlier releases

**Upgrade from v1.2.0 or earlier by copying the FIRM through FTP or SD.**
The new executable FCRAM image is outside the layout accepted by older in-app
updaters. They reject the update without replacing the existing payload.
Copy `firmftp-v1.3.0.firm` into `sd:/luma/payloads/`, power off safely, and select
it through Luma. Preserve your INI and a known-good rollback payload.
No separate timezone assets or configuration migration are needed.

## Changes

- Offline timezone map with 1×/2×/4× zoom, touch dragging, D-pad navigation and
  IANA city/region search. The complete region/city list remains available.
- Staggered QWERTY keyboard with a wider spacebar and a separate digits/symbols
  page. Password masking and cursor editing are preserved.
- Keyboard shortcuts: START accepts, B backspaces, SELECT cancels.
- UI/vector code and immutable assets use a page-protected FCRAM image,
  retaining stack guards and a 122 MiB heap.

Search matches IANA timezone names, not every city or street address. Map taps
choose representative locations rather than geographic timezone boundaries;
check the displayed zone before selecting Use timezone and saving.

## Validation

Host sanitizer/UI tests, 281 Python tests, and debug/release native builds passed
for the deployment candidate. The operator reports the deployed debug keyboard
looking good and the timezone picker working nicely. This does not establish a
release-specific hardware run, measured latency, or cold-launch/shutdown scope.
Tagged CI repeats host tests and both builds before publishing these assets.
