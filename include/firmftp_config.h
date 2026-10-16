/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "m2_radio.h"
#include "ftp.h"
#include "event_log.h"
#define FF_CONFIG_MAX 1536u
/* One private SD file; no secrets belong in the public blank template. */
typedef struct {
 M2Config wifi;
 FtpConfig ftp;
 uint8_t passphrase[64],pmk[32];
 size_t passphrase_size;
 bool raw_pmk;
 LogLevel log_level,log_display_level,log_file_level;bool log_file;size_t log_scrollback_bytes,log_file_max_bytes;unsigned log_keep_files;
} FirmftpConfig;
bool firmftp_config(const uint8_t *,size_t,FirmftpConfig *);
void firmftp_config_clear_key(FirmftpConfig *);
