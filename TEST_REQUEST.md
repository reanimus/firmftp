# RELEASE-CHECK-001 — HARDWARE_PASS; complete

`firmftp-release-63abf930fc76` passed its focused release smoke check. All three
concurrent binary/ASCII jobs passed, ordinary browsing succeeded, the retained
sentinel matched on SD, and shutdown was clean. Startup retried one association
disconnect and reached FTP ready at 18.055 seconds. No repeat is requested.

- [Original request and exact artifact identity](tests/hardware/RELEASE-CHECK-001-request.md)
- [Recorded result](tests/hardware/RELEASE-CHECK-001-result.json)
- [Sanitized log](tests/hardware/RELEASE-CHECK-001-console.log)
- [Current status](docs/STATUS.md)

Existing release ZIP/source/symbols remain unchanged; hardware results are a
post-build supplement. The original ten explicitly recorded cold-launch/normal-boot
target remains open; exact observations were not separately supplied this run.
