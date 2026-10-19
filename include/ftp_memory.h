/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#ifdef __3DS__
#define FTP_WORK __attribute__((section(".ftp_work"), aligned(32)))
#else
#define FTP_WORK
#endif
