# Hardware test requests

No active hardware request. On 2026-12-23 the operator ran debug
`firmftp-debug-640d9471892f` on an Original 3DS XL. The console's log shows
the clock synced from Cloudflare and then from the NTP Pool vendor zone, an
update check over TLS 1.3 that reported the latest version, and a clean
shutdown with no warnings. Captures from the console show the tile-based
Login details, hidden and revealed, and the Status page of Server details.
See [release coverage](docs/RELEASE.md) for the scope and remaining
uncertainty.
