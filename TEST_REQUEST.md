# Hardware handoff — no outstanding request

**STORAGE-TIMEOUTS-001 passed** on `firmftp-release-d44726cacf87` using the regular
SD card. Scripted upload/download, resume, UTF-8, metadata, rename and deletion
checks passed, and the log recorded orderly shutdown. The operator separately
confirmed cold launch, normal boot afterward and Transmit overwrite.

- [Sanitized result](tests/hardware/STORAGE-TIMEOUTS-001-result.json)
- [Completed procedure](tests/hardware/STORAGE-TIMEOUTS-001-request.md)
- [Storage timeout policy and evidence](docs/STORAGE-TIMEOUTS.md)

Maximum observed FTP filesystem latency was 11 ms. This ordinary-card regression
does not validate a ten-minute hardware operation or a new soak/AP-loss run.
The deployed release remains in place, with `ac6ba6670f88` retained for rollback.
No repeat is requested.
