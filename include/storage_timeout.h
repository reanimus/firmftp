/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

// Response budgets, not SD-controller deadlines. See docs/STORAGE-TIMEOUTS.md.
#define STORAGE_SHORT_TIMEOUT_MS 5000u
#define STORAGE_CHAIN_TIMEOUT_MS (10u * 60u * 1000u)
