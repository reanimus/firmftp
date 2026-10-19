# Static IPv4 check complete

STATIC-IP-001 is **HARDWARE_PASS** for static IPv4 startup and FTP browsing on
`firmftp-debug-56169cfa6dbd`, with the gateway omitted (default 0.0.0.0).
The configured address was ready at 12.965 seconds; DHCP remained off and two
directory listings completed. No ERROR logs or address conflict. Service stopped,
the address was cleared, and shutdown was requested at 32.007 seconds.
The operator reports: "Everything appears to work correctly."

- [Sanitized result](tests/hardware/STATIC-IP-001-result.json)
- [Archived test request](tests/hardware/STATIC-IP-001-request.md)
- [Build evidence](tests/hardware/STATIC-IP-001-build.json)
- [Deployment receipt](tests/hardware/STATIC-IP-001-deployment.json)

No hardware request is pending. The deployed static-IP configuration and rollback
payloads remain in place. A checksummed file download, nonzero gateway routing,
physical conflict/AP-loss recovery, exact cold launch and normal boot were not
separately established by this run. No repeat is requested for the scoped pass.
