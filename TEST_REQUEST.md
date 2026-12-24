# Hardware test requests

No active hardware request. On 2026-12-24 (UTC) the operator ran the v1.5.0
release candidate, `firmftp-release-c962c2417742`, on an Original 3DS XL. The
console's log shows that build connecting, the clock synced from the NTP Pool
vendor zone, an update check over TLS 1.3 that reported the latest version,
the append and server-hash checks run from a computer, and a clean shutdown
with no warnings. The operator reported the About page, Login details and a
normal boot afterward as done. Left running on battery afterwards, the same
build logged the low-battery lock at the 5% alarm and the critical-battery
shutdown at the 0% alarm. See [release coverage](docs/RELEASE.md) for the
scope and remaining uncertainty.
