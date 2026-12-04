/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "radio.h"
#include "ftp.h"
#include "event_log.h"
#include "nwm.h"
#include "net_config.h"
#define FF_CONFIG_MAX 1536u
// One private SD file; no secrets belong in the public blank template.
typedef struct {
  char nand_keys_path[NWM_KEYS_PATH_MAX];
  WifiConfig wifi;
  NetIpConfig ip;
  FtpConfig ftp;
  uint8_t passphrase[64];
  uint8_t pmk[32];
  uint8_t wep_key[16];
  size_t passphrase_size;
  bool raw_pmk;
  LogLevel log_level;
  LogLevel log_display_level;
  LogLevel log_file_level;
  bool log_file;
  size_t log_scrollback_bytes;
  size_t log_file_max_bytes;
  unsigned log_keep_files;
} FirmftpConfig;

/**
 * Parse a bounded INI buffer without retaining it; return true only if valid.
 * Omitted export_root selects sd:/; explicit roots are never replaced by a
 * fallback. The caller must validate that the selected directory exists.
 * Unknown or duplicate settings fail closed. On failure `out` remains zeroed;
 * Empty/omitted SSID selects system networks and discards all INI key/IP
 * values. An explicit SSID requires a valid key and valid paired IP settings;
 * temporary key material is wiped on every exit. The caller owns input and
 * output secrets and must clear them when no longer needed.
 */
bool firmftp_config(const uint8_t *data, size_t data_size, FirmftpConfig *out);

/** Wipe passphrase, PMK and WEP key fields after transferring them to the auth
 * owner. */
void firmftp_config_clear_key(FirmftpConfig *config);
