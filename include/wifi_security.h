/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Explicit policy; zero preserves the existing WPA2/CCMP default. Never infer
// permission to downgrade from an AP advertising another protocol or cipher.
typedef enum {
  WIFI_SECURITY_WPA2_AES,
  WIFI_SECURITY_WPA_TKIP,
  WIFI_SECURITY_WPA_AES,
  WIFI_SECURITY_WPA2_TKIP,
  WIFI_SECURITY_WEP,
  WIFI_SECURITY_OPEN,  // Saved profiles only; no implicit downgrade.
  WIFI_SECURITY_COUNT
} WifiSecurity;

static inline bool wifi_security_tkip(WifiSecurity security) {
  return security == WIFI_SECURITY_WPA_TKIP ||
         security == WIFI_SECURITY_WPA2_TKIP;
}
static inline bool wifi_security_wpa1(WifiSecurity security) {
  return security == WIFI_SECURITY_WPA_TKIP ||
         security == WIFI_SECURITY_WPA_AES;
}
static inline const char *wifi_security_name(WifiSecurity security) {
  static const char *const names[] = {
      "WPA2/AES", "WPA1/TKIP", "WPA1/AES", "WPA2/TKIP", "WEP", "Open"};
  return (unsigned)security < WIFI_SECURITY_COUNT ? names[security] : "INVALID";
}

// Build the exact association IE for the selected WPA protocol/cipher. The
// caller supplies 24 bytes; WEP, Open or an invalid policy returns zero.
size_t wifi_security_ie(WifiSecurity security, uint8_t out[24]);
