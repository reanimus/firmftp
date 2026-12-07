# firmftp v1.3.1

## Changes

The updater now validates load layouts against Luma3DS's accepted RAM regions
and entrypoint rules instead of firmftp's current linker map. Future changes to
our code, assets, heap or stack placement no longer need a preliminary updater
release merely to expand project-specific address windows.

It accepts empty section slots, arbitrary ordering, multiple sections in one
RAM region and an optional ARM11 entrypoint. Full-file and section SHA-256,
alignment, Luma's staging-buffer exclusion and bounded file reads remain checked.
The separate 4 MiB download/resource limit is unchanged.

## Installation

**v1.3.0 users can use Server → Check for updates.** The v1.3.1 binary still uses
the image layout accepted by v1.3.0.

Users on v1.2.0 or earlier must copy `firmftp-v1.3.1.firm` into
`sd:/luma/payloads/` through FTP or SD, power off safely, and select it in Luma.
Their installed updater cannot accept the FCRAM layout introduced in v1.3.0.
Preserve the INI and a known-good rollback payload; no settings migration is needed.

## Validation

Host regressions exercise Luma RAM boundaries, staging overlap, empty/reordered
sections, shared source ranges, optional ARM11/Thumb entrypoints, file gaps and
trailers, truncated/out-of-range reads, alignment, overflow and hash failures.
Tagged CI runs the complete sanitizer/Python suite and builds and packages both
native variants before publication. This validator change has no new hardware
installation result; the preceding keyboard/timezone-picker hardware observations
remain scoped to those UI features.
