# Project status

firmftp is a released standalone 3DS FTP server, with native Wi-Fi, saved NAND
network/firmware loading, full-SD file management, resume, ASCII/binary transfers,
mDNS and persistent recovery. Its two-screen LVGL interface includes settings,
logging, an offline timezone map/search picker, manual NIST time sync and manual
HTTPS software updates. The keyboard/timezone picker and successful upgrades
have operator confirmation; they are not outstanding implementation tasks.

[GitHub Releases](https://github.com/reanimus/firmftp/releases) contains public
builds. `include/release_version.h` identifies the source version; bundle manifests
identify exact inputs and artifacts. A version tag publishes verified artifacts
from a successful build of the same commit, waiting for or requesting that build
when needed. Branch and tag pushes do not independently repeat the full pipeline.

Use these guides for different questions:

- [Setup](../README.md): installation, defaults and controls.
- [Support](RELEASE.md): hardware evidence, operational limits and migration.
- [Maintenance](MAINTENANCE.md): open improvement opportunities, not completed work.
- [Build/test/deploy](TESTING.md): reproducible validation and operational procedures.
- [Software updates](UPDATES.md): updater validation, installation and trust.
- [Documentation index](INDEX.md): subsystem ownership and behavior guides.
- [Test request](../TEST_REQUEST.md): active operator handoff, when one is needed.

No broad compatibility, performance or security guarantee follows from a scoped
hardware pass. Keep evidence in RELEASE and the relevant subsystem guide rather
than repeating partly overlapping status histories here. Completed requests,
raw logs, receipts and per-build chronology belong under ignored `local/` paths.
Git history preserves past investigations and plans.
