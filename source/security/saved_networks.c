/* SPDX-License-Identifier: GPL-3.0-only */
#include "saved_networks.h"
#include <string.h>

static uint16_t le16(const uint8_t *p) {
  return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}
static uint32_t le32(const uint8_t *p) {
  return le16(p) | (uint32_t)le16(p + 2) << 16;
}
static uint16_t checksum(const uint8_t *bytes, size_t size) {
  uint16_t crc = 0;
  while (size--) {
    crc ^= *bytes++;
    for (unsigned bit = 0; bit < 8; ++bit) {
      crc = (uint16_t)((crc >> 1) ^ (crc & 1 ? 0xa001 : 0));
    }
  }
  return crc;
}

SystemSaveError saved_networks_parse(const uint8_t *config,
                                     size_t size,
                                     SavedNetworks *out) {
  if (!out) {
    return SYSTEM_SAVE_FORMAT;
  }
  memset(out, 0, sizeof(*out));
  if (!config || size != SYSTEM_CONFIG_SIZE) {
    return SYSTEM_SAVE_FORMAT;
  }
  unsigned entries = le16(config), data_offset = le16(config + 2);
  if (data_offset < 4 || data_offset > size ||
      entries > (data_offset - 4) / 12) {
    return SYSTEM_SAVE_FORMAT;
  }
  const uint8_t *slots[3] = {0};
  for (unsigned i = 0; i < entries; ++i) {
    const uint8_t *entry = config + 4 + 12 * i;
    uint32_t id = le32(entry), offset = le32(entry + 4);
    size_t bytes = le16(entry + 8);
    if (bytes > 4 &&
        (offset < data_offset || offset > size || bytes > size - offset)) {
      return SYSTEM_SAVE_FORMAT;
    }
    if (id >= 0x80000 && id <= 0x80002) {
      if (bytes != 0xc00 || slots[id - 0x80000]) {
        return SYSTEM_SAVE_FORMAT;
      }
      slots[id - 0x80000] = config + offset;
    }
  }
  for (unsigned slot = 0; slot < 3; ++slot) {
    const uint8_t *block = slots[slot];
    if (!block) {
      continue;
    }
    // All-zero unused slots are normal. Enabled flags have only been
    // documented as booleans: reject unknown encodings instead of guessing.
    bool populated = block[4] || block[0xac];
    if (!populated) {
      continue;
    }
    if (checksum(block + 4, 0x410) != le16(block + 2) || block[0x340] > 1) {
      ++out->skipped;
      continue;
    }
    NetIpConfig ip = {.manual = !block[0x340]};
    if (ip.manual) {
      memcpy(ip.address, block + 0x344, 4);
      memcpy(ip.gateway, block + 0x348, 4);
      memcpy(ip.netmask, block + 0x34c, 4);
    }
    if (!net_ip_config_valid(&ip)) {
      ++out->skipped;
      continue;
    }
    for (unsigned record = 0; record < 2; ++record) {
      const uint8_t *network = block + (record ? 0xac : 4);
      if (!network[0] || !network[1]) {
        continue;
      }
      uint8_t security_type = network[0x25];
      bool open = security_type == 0;
      bool wep = security_type >= 1 && security_type <= 3;
      static const uint8_t wep_sizes[] = {5, 13, 16};
      uint8_t key_size = wep ? wep_sizes[security_type - 1] : 32;
      uint8_t key_bits = 0, padding_bits = 0;
      for (unsigned i = 0; i < 32; ++i) {
        if (i < key_size) {
          key_bits |= network[0x68 + i];
        } else {
          padding_bits |= network[0x68 + i];
        }
      }
      // Controlled WEP-128 record: 0x28 is text, 0x68 is decoded key bytes
      // with zero padding. Type determines length; never treat binary keys as
      // NUL-terminated text (the evidence key starts with a zero byte).
      if (network[0] != 1 || network[1] != 1 || network[2] != record ||
          security_type > 7 || !network[0x24] || network[0x24] > 32 ||
          (wep ? padding_bits != 0 : (!open && !key_bits))) {
        ++out->skipped;
        continue;
      }
      SavedNetwork *destination = &out->networks[out->count++];
      if (open) {
        // Stale key/passphrase bytes have no meaning for an open profile.
        // Do not retain them or synthesize credentials.
        destination->wifi.security = WIFI_SECURITY_OPEN;
      } else if (wep) {
        destination->wifi.security = WIFI_SECURITY_WEP;
        destination->wifi.wep_key_size = key_size;
        // No saved auth/key-slot fields are established. Use the documented
        // application defaults; an explicit INI can select shared auth/slots.
        destination->wifi.wep_key_index = 0;
        destination->wifi.wep_shared_auth = false;
        memcpy(destination->wep_key, network + 0x68, key_size);
      } else {
        static const WifiSecurity security[] = {WIFI_SECURITY_WPA_TKIP,
                                                WIFI_SECURITY_WPA2_TKIP,
                                                WIFI_SECURITY_WPA_AES,
                                                WIFI_SECURITY_WPA2_AES};
        destination->wifi.security = security[security_type - 4];
        memcpy(destination->pmk, network + 0x68, 32);
      }
      destination->wifi.ssid_length = network[0x24];
      memcpy(destination->wifi.ssid, network + 4, network[0x24]);
      destination->ip = ip;
      destination->slot = (uint8_t)(slot + 1);
      destination->record = (uint8_t)record;
    }
  }
  out->selected = out->count;
  return out->count ? SYSTEM_SAVE_OK : SYSTEM_SAVE_PROFILES;
}

// Rank protocols, not enum values or cipher names. AES/TKIP within the same
// WPA generation share a tier; the configured cipher must still match exactly.
static unsigned security_priority(WifiSecurity security) {
  switch (security) {
    case WIFI_SECURITY_WPA2_AES:
    case WIFI_SECURITY_WPA2_TKIP:
      return 0;
    case WIFI_SECURITY_WPA_AES:
    case WIFI_SECURITY_WPA_TKIP:
      return 1;
    case WIFI_SECURITY_WEP:
      return 2;
    case WIFI_SECURITY_OPEN:
      return 3;
    default:
      return 4;
  }
}

static bool prefer_candidate(const SavedNetworks *saved,
                             unsigned candidate,
                             int16_t strength,
                             int16_t selected_strength) {
  unsigned selected = saved->selected;
  if (selected >= saved->count) {
    return true;
  }
  unsigned candidate_failure = saved->failure_order[candidate];
  unsigned selected_failure = saved->failure_order[selected];
  if (candidate_failure != selected_failure) {
    // Unfailed first, otherwise least recently failed. Unlike a security-only
    // failed tier, this lets every visible failed profile get another attempt.
    return candidate_failure < selected_failure;
  }
  unsigned candidate_priority =
      security_priority(saved->networks[candidate].wifi.security);
  unsigned selected_priority =
      security_priority(saved->networks[selected].wifi.security);
  if (candidate_priority != selected_priority) {
    return candidate_priority < selected_priority;
  }
  return strength > selected_strength ||
         (strength == selected_strength && candidate < selected);
}

void saved_networks_result(SavedNetworks *saved,
                           WifiSessionError error,
                           bool served) {
  if (!saved || saved->count > SAVED_NETWORK_MAX ||
      saved->selected >= saved->count) {
    return;
  }
  bool failed = error == WIFI_ASSOC_TIMEOUT || error == WIFI_DISCONNECTED ||
                error == WIFI_EAPOL_TIMEOUT || error == WIFI_AUTH_TIMEOUT ||
                error == WIFI_AUTH_FAILED || error == WIFI_GROUP_TIMEOUT ||
                error == WIFI_DHCP_TIMEOUT || error == NET_IP_CONFLICT ||
                error == NET_IP_TIMEOUT || error == NET_IP_LOST ||
                error == WIFI_TKIP_MIC_FAILURE;
  if (!served && !failed) {
    return;
  }
  unsigned previous = saved->failure_order[saved->selected];
  unsigned newest = 0;
  for (unsigned i = 0; i < saved->count; ++i) {
    if (previous && saved->failure_order[i] > previous) {
      --saved->failure_order[i];
    }
    if (i != saved->selected && saved->failure_order[i] > newest) {
      newest = saved->failure_order[i];
    }
  }
  saved->failure_order[saved->selected] = served ? 0 : (uint8_t)(newest + 1);
}

void saved_networks_observe(SavedNetworks *saved,
                            WifiSession *connection,
                            const uint8_t *packet,
                            size_t size) {
  if (!saved || !connection || saved->count > SAVED_NETWORK_MAX || !packet ||
      size < 2) {
    return;
  }
  if (le16(packet) != 0x1004) {
    wifi_observe_scan(connection, packet, size);
    return;
  }
  const WifiConfig *original = connection->config;
  int16_t incoming_strength = size >= 8 ? (int16_t)le16(packet + 6) : 0;
  for (unsigned i = 0; i < saved->count; ++i) {
    bool selected = connection->result.selected;
    int16_t strength = connection->result.selected_rssi;
    bool preferred =
        !selected || prefer_candidate(saved, i, incoming_strength, strength);
    // Keep all validation/counters in the production observer. Temporarily
    // control its RSSI-only replacement gate, without copying a whole session
    // onto the native stack. Rejected candidates cannot change AP metadata.
    connection->result.selected = !preferred;
    connection->result.selected_rssi = INT16_MAX;
    connection->config = &saved->networks[i].wifi;
    uint32_t eligible = connection->result.eligible_events;
    wifi_observe_scan(connection, packet, size);
    bool accepted = connection->result.eligible_events != eligible;
    if (accepted) {
      // Observe even candidates that lose the ranking gate. Use the production
      // parser's eligibility decision; malformed/security-mismatched frames
      // must not inflate a profile's peak or imply it was a usable candidate.
      SavedNetworkScan *scan = &saved->scan[i];
      if (!scan->eligible_events || incoming_strength > scan->peak_rssi) {
        scan->peak_rssi = incoming_strength;
      }
      if (scan->eligible_events != UINT32_MAX) {
        ++scan->eligible_events;
      }
    }
    if (preferred && accepted) {
      saved->selected = i;
    } else {
      connection->result.selected = selected;
      connection->result.selected_rssi = strength;
    }
  }
  connection->config = original;
}
