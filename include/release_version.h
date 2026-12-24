/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
// Release automation requires the stable tag to match this version exactly.
#define FIRMFTP_VERSION "1.5.0"
// UTC date this version was prepared for release, as YYYY-MM-DD. The updater
// rejects clocks more than a day earlier, so set it with the version and
// never to a future date; release automation checks both.
#define FIRMFTP_RELEASE_DATE "2026-12-24"
