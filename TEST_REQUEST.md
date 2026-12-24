# Hardware test requests

No active hardware request. On 2026-12-24 (UTC) the operator launched three
debug builds of the v1.5.1 log colors and themes on an Original 3DS XL:
`firmftp-debug-9b75ab1e1ce8`, `firmftp-debug-3a5ada597e8f` and
`firmftp-debug-8b25e3495699`. On the first, the operator cycled the six themes
it had, reported that they look all right and saved one; the saved `log_theme`
line was read back from the console's INI and both later builds started with
it. The console's log files show the first two builds booting, serving FTP and
shutting down cleanly, and keep their level letters. The last build, which has
all ten themes and matches v1.5.1 apart from the version number, was reported
launched and served FTP.

Not confirmed on hardware: how the System theme's magenta and brighter red
rows, the four themes added last and the clipped dropdown highlight look, and
the v1.5.1 release variant. See [release coverage](docs/RELEASE.md) for the
scope and remaining uncertainty.
