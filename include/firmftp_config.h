/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "radio.h"
#include "ftp.h"
#include "event_log.h"
#include "nwm.h"
#include "net_config.h"
#include "settings.h"
#define FF_CONFIG_MAX SETTINGS_CONFIG_MAX
// One optional private SD file; public defaults contain no private secrets.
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
  uint32_t screen_timeout_seconds;
  uint32_t new3ds_boost;
  uint32_t low_battery_lock;
  uint32_t critical_battery_drain;
  uint32_t log_theme;  // Index below SETTINGS_LOG_THEMES; 0 when omitted.
  float brightness;    // Normalized 0..1 across the calibrated model range.
  uint8_t legacy_backlight;  // Nonzero only for an old nits setting without
                             // brightness.
  bool log_file;
  size_t log_scrollback_bytes;
  size_t log_file_max_bytes;
  unsigned log_keep_files;
} FirmftpConfig;

/**
 * Parse a bounded INI buffer without retaining it; return true only if valid.
 * FTP always shares SD; the obsolete export_root setting is ignored.
 * Unknown or duplicate settings fail closed. On failure `out` remains zeroed;
 * Empty/omitted SSID selects system networks and discards all INI key/IP
 * values. An explicit SSID requires a valid key and valid paired IP settings;
 * temporary key material is wiped on every exit. The caller owns input and
 * output secrets and must clear them when no longer needed.
 */
bool firmftp_config(const uint8_t *data, size_t data_size, FirmftpConfig *out);

// Only a one-based physical line number or a fixed group description is
// returned. Never retain or echo untrusted key names or private values.
typedef struct {
  unsigned line;
  const char *problem;
} ConfigIssue;
bool firmftp_config_diagnose(const uint8_t *data,
                             size_t data_size,
                             FirmftpConfig *out,
                             ConfigIssue *issue);

/** Wipe passphrase, PMK and WEP key fields after transferring them to the auth
 * owner. */
void firmftp_config_clear_key(FirmftpConfig *config);
