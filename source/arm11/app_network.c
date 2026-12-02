/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_network.h"
#include "log_native.h"
#include <string.h>

bool app_network_prepare(AppNetwork *network, const AppNetworkHooks *hooks) {
  network->saved_error = 0;
  wifi_secret_clear(&network->material, sizeof(network->material));
  if (!network->settings.wifi.ssid_length) {
    if (!network->saved_loaded) {
      hooks->stage("SYSTEM NETWORKS", 0);
      log_native_pause();
      uint32_t error = saved_networks_load_native(
          network->settings.nand_keys_path, &network->saved, hooks->cancel);
      if (error) {
        network->saved_error = error;
        event_log(hooks->log,
                  LOG_ERROR,
                  "network",
                  "System network loading failed (result %lu); configure an "
                  "explicit SSID to override",
                  (unsigned long)error);
        network->credentials.error = WIFI_CREDENTIAL_IO;
        network->credentials.filesystem_error = error;
        hooks->stage_error("FAIL SYSTEM NETWORKS", error);
        return false;
      }
      network->saved_loaded = true;
      event_log(hooks->log,
                LOG_INFO,
                "network",
                "Loaded %u saved network(s) from NAND",
                network->saved.count);
      if (network->saved.skipped) {
        event_log(hooks->log,
                  LOG_WARN,
                  "network",
                  "Skipped %u unsupported or invalid saved network record(s)",
                  network->saved.skipped);
      }
    }
    network->saved.selected = network->saved.count;
    return true;  // Selection and fresh entropy happen after scanning.
  }
  app_network_forget_saved(network);
  hooks->stage("AUTH / DEVICE ENTROPY", 0);
  return !wifi_load_credentials_native(
      &network->wifi,
      (network->settings.raw_pmk || network->wifi.security == WIFI_SECURITY_WEP)
          ? NULL
          : network->settings.passphrase,
      network->wifi.security == WIFI_SECURITY_WEP
          ? 0
          : network->settings.passphrase_size,
      network->settings.raw_pmk && network->wifi.security != WIFI_SECURITY_WEP
          ? network->settings.pmk
          : NULL,
      network->wifi.security == WIFI_SECURITY_WEP ? network->settings.wep_key
                                                  : NULL,
      &network->material,
      &network->credentials,
      hooks->cancel);
}

// The cache owns private profile bytes across scans. Copy its paired Wi-Fi/IP
// settings, then give the credential loader borrowed key inputs; material owns
// the result until authentication and TCP/IP seeding have consumed it.
bool app_network_select(AppNetwork *network,
                        const SavedNetwork *selected,
                        const AppNetworkHooks *hooks) {
  network->wifi = selected->wifi;
  network->settings.ip = selected->ip;
  event_log(hooks->log,
            LOG_INFO,
            "network",
            "Connecting using saved network slot %u (%s)",
            selected->slot,
            selected->ip.manual ? "static IPv4" : "DHCP");
  hooks->stage("AUTH / DEVICE ENTROPY", 0);
  return !wifi_load_credentials_native(
      &network->wifi,
      NULL,
      0,
      (network->wifi.security == WIFI_SECURITY_WEP ||
       network->wifi.security == WIFI_SECURITY_OPEN)
          ? NULL
          : selected->pmk,
      network->wifi.security == WIFI_SECURITY_WEP ? selected->wep_key : NULL,
      &network->material,
      &network->credentials,
      hooks->cancel);
}

const RadioScanPlan *app_network_scan_plan(AppNetwork *network) {
  // Borrow profiles from the persistent application owners; the radio never
  // keeps a stack pointer or copies credentials. Rebuilt after each INI reload.
  RadioScanPlan *plan = &network->scan_plan;
  _Static_assert(
      (unsigned)SAVED_NETWORK_MAX <= (unsigned)RADIO_SCAN_NETWORK_MAX,
      "Every saved profile must fit in the directed scan plan");
  memset(plan, 0, sizeof(*plan));
  if (network->saved_loaded) {
    plan->count = network->saved.count;
    for (unsigned i = 0; i < plan->count; ++i) {
      plan->networks[i] = &network->saved.networks[i].wifi;
    }
  } else {
    const WifiConfig *profile = &network->wifi;
    if (profile->ssid_length) {
      plan->networks[plan->count++] = profile;
    }
  }
  return plan;
}

void app_network_forget_saved(AppNetwork *network) {
  wifi_secret_clear(&network->saved, sizeof(network->saved));
  network->saved_loaded = false;
}
