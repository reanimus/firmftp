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
release-specific validation, explicit cold-launch scope and the full settings
persistence checklist remain pending.
It is usable on the documented hardware; no public release has been published.

- [Support and limitations](RELEASE.md): tested configurations and coverage gaps.
- [Build and testing](TESTING.md): reproducible validation and deployment commands.
- [Maintenance](MAINTENANCE.md): remaining engineering work and optional features.
- [Current test request](../TEST_REQUEST.md): an active operator handoff, when needed.

Runtime source, dependency pins, regression tests and current guides belong in
Git. Per-run build receipts, deployment records, completed requests and console
logs belong under ignored `local/` paths. Build manifests and immutable bundles
identify their own source, tools and artifacts; they are not a running diary in
the documentation. Historical records remain available in earlier Git revisions.
