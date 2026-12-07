# Project status

firmftp provides native Wi-Fi and passive FTP on a chainloaded 3DS, including
file management, resume, ASCII/binary transfers, logging and network recovery.
The Settings tab previews/saves brightness and independent log thresholds; the
operator reported the focused settings check looking good. The new masked
username/password keyboard, live login updates, endpoint/file-log settings, whole-SD sharing, write-protection policy, and
advanced preferences, passive-range editing and the normalized brightness slider
are HARDWARE_PENDING. Settings submenu navigation, unit-aware size editing,
retention stepper and IANA timezone selection are also HARDWARE_PENDING.
Timezone data is now embedded in a fourth FIRM section, removing the SD file
dependency. The operator reported that the deployed debug build works well;
explicit cold-launch scope and the full settings persistence checklist remain
pending.
An offline SVG timezone map/search prototype is implemented, with IANA city-name
search, touch/controller selection, explicit confirmation and the original zone
list. It places UI/vector code and assets in a page-protected FCRAM image while
preserving stack guards. The operator reports the timezone picker working nicely
and the staggered QWERTY keyboard looking good (scoped debug HARDWARE_PASS).
No cold-launch, shutdown, original-model rendering-latency or release-variant
result is inferred; see [timezone limits](TIMEZONES.md).
Main navigation and Settings sections use LVGL tabviews with pill styling,
controller navigation and touch swiping disabled. Settings uses a shallow sibling
hierarchy, and core 0 has a guarded 64 KiB FCRAM application stack; bootstrap and
other-core stacks are unchanged. UI sanitizer regressions and both native variants
pass. The operator confirmed HARDWARE_PASS for leaving Settings > Files open
through connection completion without crashing, covering the previous stack-guard
failure. Broader settings navigation, cold-launch scope and shutdown/normal boot
are not separately confirmed for this change.
The follow-up UI module split and relocation of immutable font tables into the
existing FCRAM data section are BUILD_VERIFIED for both variants; the
release UI was reported to look good by the operator. No additional cold-launch
or settings-persistence scope is inferred. Manual NIST time sync has a
HARDWARE_PASS based on operator feedback; reboot persistence and network-failure
behavior are not separately hardware-confirmed.
Missing-INI startup with public defaults, first-save creation and reboot
persistence are HARDWARE_PASS based on operator confirmation. Version-tag
releases publish only after formatting, host tests and both native builds pass.
Manual update checking and confirmed replacement of the loader-provided SD payload
are implemented. The operator reports the release update-check retry working
correctly after moving HTTPS scratch into its heap owner (HARDWARE_PASS for that
manual check). Loader-path confirmation and actual installation/relaunch remain
HARDWARE_PENDING; cold-launch and shutdown details were not separately reported.
See [updates](UPDATES.md) for the validation and publication boundary.
Published assets are available from [GitHub Releases](https://github.com/reanimus/firmftp/releases).

- [Support and limitations](RELEASE.md): tested configurations and coverage gaps.
- [Build and testing](TESTING.md): reproducible validation and deployment commands.
- [Maintenance](MAINTENANCE.md): remaining engineering work and optional features.
- [Current test request](../TEST_REQUEST.md): an active operator handoff, when needed.

Runtime source, dependency pins, regression tests and current guides belong in
Git. Per-run build receipts, deployment records, completed requests and console
logs belong under ignored `local/` paths. Build manifests and immutable bundles
identify their own source, tools and artifacts; they are not a running diary in
the documentation. Historical records remain available in earlier Git revisions.
