# NAMING-001 — focused HARDWARE_PASS

Build: `firmftp-release-5c794d7df4c4`.
FIRM SHA-256: `6bee7450d784c0e09d2a1c706fecebd5f52f10aebdba70e7d35cfb82b6c8dba2`.

The scripted three-job binary/ASCII check passed, the SD sentinel matches, and
the console log confirms startup, one group rekey and clean service shutdown.
No filesystem or I/O errors; only the configured full-SD export warning.

[Result](tests/hardware/NAMING-001-result.json) ·
[Sanitized console log](tests/hardware/NAMING-001-console.log) ·
[Original request](tests/hardware/NAMING-001-request.md).

Exact cold-launch procedure, physical poweroff, normal boot and Transmit browsing
were not separately described; the recorded pass covers the observed behavior.
No new soak, AP-loss test or cold-launch repetition count is inferred.
No further operator action is requested for this refactor.
