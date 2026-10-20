/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "radio.h"
#include <string.h>

static uint16_t read_le16(const uint8_t *p) {
  return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}

static uint32_t read_le32(const uint8_t *p) {
  return read_le16(p) | (uint32_t)read_le16(p + 2) << 16;
}

RadioError radio_decode_htc(RadioTransport *transport,
                            const uint8_t *packet,
                            size_t packet_bytes,
                            uint8_t *endpoint,
                            const uint8_t **payload,
                            size_t *length) {
  if (!transport || !packet || !endpoint || !payload || !length) {
    return RADIO_ARGUMENT;
  }
  RadioResult *radio_result = &transport->result;
  radio_result->htc.check = RADIO_HTC_CHECK_HEADER;
  if (packet_bytes < 6 || packet_bytes > RADIO_PACKET_MAX ||
      read_le16(packet + 2) != packet_bytes - 6 ||
      packet[0] >= RADIO_ENDPOINTS || (packet[1] & ~3u)) {
    return RADIO_HTC_FORMAT;
  }
  radio_result->htc.check = RADIO_HTC_CHECK_ENDPOINT;
  if (packet[0] && !radio_result->endpoints[packet[0]].service) {
    return RADIO_HTC_FORMAT;
  }
  radio_result->htc.check = RADIO_HTC_CHECK_TRAILER;
  size_t trailer = (packet[1] & 2u) ? packet[4] : 0;
  if (trailer > packet_bytes - 6 || ((packet[1] & 2u) && trailer < 2)) {
    return RADIO_HTC_FORMAT;
  }
  // Parse transactionally: malformed/duplicate credit returns cannot mutate
  // available credits or debts before the entire trailer has been checked.
  uint16_t returned[RADIO_ENDPOINTS] = {0};
  unsigned total = 0;
  uint32_t lookahead = 0;
  bool have_lookahead = false;
  for (size_t offset = packet_bytes - trailer; offset < packet_bytes;) {
    if (packet_bytes - offset < 2) {
      return RADIO_HTC_FORMAT;
    }
    uint8_t id = packet[offset++], bytes = packet[offset++];
    if (bytes > packet_bytes - offset) {
      return RADIO_HTC_FORMAT;
    }
    if (id == 1) {
      radio_result->htc.check = RADIO_HTC_CHECK_CREDIT_REPORT;
      if (!bytes || bytes % 2) {
        return RADIO_HTC_CREDITS;
      }
      for (unsigned i = 0; i < bytes; i += 2) {
        unsigned credit_endpoint = packet[offset + i],
                 count = packet[offset + i + 1];
        if (!credit_endpoint || credit_endpoint >= RADIO_ENDPOINTS ||
            !radio_result->endpoints[credit_endpoint].service ||
            count + returned[credit_endpoint] >
                radio_result->endpoints[credit_endpoint].debt) {
          return RADIO_HTC_CREDITS;
        }
        returned[credit_endpoint] += (uint16_t)count;
        total += count;
      }
    } else if (id == 2) {
      if (bytes != 6 || have_lookahead) {
        return RADIO_HTC_FORMAT;
      }
      have_lookahead = true;
      if ((packet[offset] ^ packet[offset + 5]) == 255u) {
        lookahead = read_le32(packet + offset + 1);
        if ((lookahead & 255u) >= RADIO_ENDPOINTS ||
            (lookahead >> 16) > RADIO_PACKET_MAX - 6) {
          return RADIO_HTC_FORMAT;
        }
      }
    } /* Unknown, length-checked trailer records are ignored. */
    radio_result->htc.check = RADIO_HTC_CHECK_TRAILER;
    offset += bytes;
  }
  radio_result->htc.check = RADIO_HTC_CHECK_CREDIT_REPORT;
  if (total + radio_result->credit_available > radio_result->credit_total) {
    return RADIO_HTC_CREDITS;
  }
  for (unsigned i = 1; i < RADIO_ENDPOINTS; ++i) {
    radio_result->endpoints[i].debt -= returned[i];
  }
  radio_result->credit_available += (uint16_t)total;
  radio_result->credit_returned += (uint16_t)total;
  transport->lookahead = lookahead;
  *endpoint = packet[0];
  *payload = packet + 6;
  *length = packet_bytes - 6 - trailer;
  radio_result->htc.payload_bytes = (uint16_t)*length;
  radio_result->htc.check = RADIO_HTC_CHECK_NONE;
  return RADIO_OK;
}

static bool mac_valid(const uint8_t *p) {
  uint8_t any = 0;
  for (unsigned i = 0; i < 6; ++i) {
    any |= p[i];
  }
  return any && !(p[0] & 1);
}

static bool frequency_valid(uint16_t f) {
  return (f >= 2412 && f <= 2472 && (f - 2412) % 5 == 0) || f == 2484;
}

static RadioError channel_list(RadioResult *radio_result,
                               const uint8_t *p,
                               size_t n) {
  RadioChannelDiagnostic *h = &radio_result->channel;
  memset(h, 0, sizeof(*h));
  h->payload_bytes = (uint16_t)n;
  h->entry_index = UINT8_MAX;
  // Calico Ar6kWmiChannelList and the pinned Linux WMI_CHANNEL_LIST_REPLY
  // describe reserved/count bytes followed by little-endian MHz words.
  // M2-004 observed count 13 in a 30-byte body (28 required). Both reference
  // receivers consume only count entries. The surplus word's meaning is
  // unknown; it must never add a channel to the accepted list.
  if (n >= 2) {
    h->reserved = p[0];
    h->count = p[1];
    h->expected_bytes = (uint16_t)(2u + 2u * p[1]);
    h->header_valid = true;
  }
  h->check = RADIO_CHANNEL_CHECK_STATE;
  if (!radio_result->wmi_ready || radio_result->stage != RADIO_CHANNEL_QUERY ||
      radio_result->channels_ready) {
    return RADIO_CHANNEL_LIST;
  }
  h->check = RADIO_CHANNEL_CHECK_HEADER;
  if (n < 2) {
    return RADIO_CHANNEL_LIST;
  }
  h->check = RADIO_CHANNEL_CHECK_COUNT;
  if (!p[1] || p[1] > RADIO_CHANNELS) {
    return RADIO_CHANNEL_LIST;
  }
  h->check = RADIO_CHANNEL_CHECK_LENGTH;
  size_t required = 2u + 2u * p[1];
  // This profile permits the compact form or one observed surplus word,
  // never a partial word, missing entries, or arbitrary trailing data.
  if (n != required && n != required + 2u) {
    return RADIO_CHANNEL_LIST;
  }
  for (unsigned i = 0; i < p[1]; ++i) {
    uint16_t f = read_le16(p + 2 + 2 * i);
    h->entry_index = (uint8_t)i;
    h->frequency = f;
    h->entry_valid = true;
    h->check = RADIO_CHANNEL_CHECK_FREQUENCY;
    if (!frequency_valid(f)) {
      return RADIO_CHANNEL_LIST;
    }
    h->check = RADIO_CHANNEL_CHECK_DUPLICATE;
    for (unsigned j = 0; j < i; ++j) {
      if (f == read_le16(p + 2 + 2 * j)) {
        return RADIO_CHANNEL_LIST;
      }
    }
  }
  radio_result->channel_count = p[1];
  for (unsigned i = 0; i < p[1]; ++i) {
    radio_result->channels[i] = read_le16(p + 2 + 2 * i);
  }
  radio_result->channels_ready = true;
  h->check = RADIO_CHANNEL_CHECK_NONE;
  h->entry_index = UINT8_MAX;
  h->frequency = 0;
  h->entry_valid = false;
  return RADIO_OK;
}

static RadioError reject_beacon(RadioTransport *transport) {
  // Do not forward an untrusted, malformed observation to network selection.
  transport->event_ignored = true;
  if (transport->result.rejected_bss != UINT32_MAX) {
    ++transport->result.rejected_bss;
  }
  return RADIO_OK;
}

static RadioError bss(RadioTransport *transport, const uint8_t *p, size_t n) {
  RadioResult *radio_result = &transport->result;
  // Nintendo READY selects the full 16-byte header, then beacon fixed
  // timestamp/interval/capabilities (12 bytes), then bounded 802.11 IEs.
  if (n < 16) {
    return RADIO_WMI_FORMAT;
  }
  uint16_t f = read_le16(p);
  if (!frequency_valid(f) || p[2] > 2) {
    return RADIO_WMI_FORMAT;
  }
  bool on_list = false;
  for (unsigned i = 0; i < radio_result->channel_count; ++i) {
    if (radio_result->channels[i] == f) {
      on_list = true;
    }
  }
  if (!on_list) {
    return RADIO_CHANNEL_LIST;
  }
  // The firmware header above must match its selected format/channel list.
  // The beacon contents below come from surrounding APs; rejecting one must
  // not stop the scan or discard other usable observations.
  if (n < 28 || !mac_valid(p + 6)) {
    return reject_beacon(transport);
  }
  const uint8_t *ssid = NULL;
  size_t ssid_len = 0;
  bool rsn = false;
  for (size_t at = 28; at < n;) {
    if (n - at < 2) {
      return reject_beacon(transport);
    }
    unsigned id = p[at++], len = p[at++];
    if (len > n - at) {
      return reject_beacon(transport);
    }
    if (id == 0) {
      if (ssid || len > 32) {
        return reject_beacon(transport);
      }
      ssid = p + at;
      ssid_len = len;
    } else if (id == 48) {
      if (rsn || len < 2 || read_le16(p + at) != 1) {
        return reject_beacon(transport);
      }
      rsn = true;
    }
    at += len;
  }
  if (!ssid) {
    return reject_beacon(transport);
  }
  if (radio_result->bss_events != UINT16_MAX) {
    ++radio_result->bss_events;
  }
  bool match = transport->config && transport->config->ssid_length &&
               ssid_len == transport->config->ssid_length &&
               !memcmp(ssid, transport->config->ssid, ssid_len);
  unsigned index = 0;
  while (index < radio_result->ap_count &&
         memcmp(radio_result->aps[index].bssid, p + 6, 6)) {
    ++index;
  }
  if (index == radio_result->ap_count) {
    if (index == RADIO_AP_MAX) {
      if (radio_result->ap_overflow != UINT16_MAX) {
        ++radio_result->ap_overflow;
      }
      if (!match) {
        return RADIO_OK;
      }
      // Keep the known AP observable even in a crowded environment.
      index = 0;
      while (index < RADIO_AP_MAX && radio_result->aps[index].target_match) {
        ++index;
      }
      if (index == RADIO_AP_MAX) {
        return RADIO_OK;
      }
      memset(&radio_result->aps[index], 0, sizeof(radio_result->aps[index]));
    } else {
      ++radio_result->ap_count;
    }
  }
  RadioAp *a = &radio_result->aps[index];
  if (match && !a->target_match) {
    ++radio_result->target_count;
  }
  a->target_match |= match;
  memcpy(a->bssid, p + 6, 6);
  a->frequency = f;
  a->rssi = (int16_t)read_le16(p + 4);
  a->security =
      (uint8_t)(((read_le16(p + 26) & 16u) ? 1u : 0u) | (rsn ? 2u : 0u));
  return RADIO_OK;
}

RadioError radio_decode_wmi(RadioTransport *transport,
                            const uint8_t *p,
                            size_t n) {
  if (!transport || !p) {
    return RADIO_ARGUMENT;
  }
  transport->event_ignored = false;
  if (n < 2 || n > RADIO_PACKET_MAX - 6) {
    return RADIO_WMI_FORMAT;
  }
  RadioResult *radio_result = &transport->result;
  uint16_t id = read_le16(p);
  p += 2;
  n -= 2;
  radio_result->last_event = id;
  radio_result->last_event_size = (uint16_t)n;
  switch (id) {
    case 0x1001:
      if (n != 16 || radio_result->wmi_ready || !mac_valid(p)) {
        return RADIO_WMI_FORMAT;
      }
      radio_result->phy = p[6];
      radio_result->wmi_version = read_le32(p + 8);
      radio_result->wmi_version12 = read_le16(p + 12);
      radio_result->wmi_version14 = read_le16(p + 14);
      radio_result->wmi_ready = true;
      return RADIO_OK;
    case 0x000e:
      return channel_list(radio_result, p, n);
    case 0x1004:
      if (!radio_result->wmi_ready ||
          radio_result->stage != RADIO_PASSIVE_SCAN ||
          radio_result->scan_done) {
        return RADIO_WMI_FORMAT;
      }
      return bss(transport, p, n);
    case 0x100a:
      if (radio_result->stage != RADIO_PASSIVE_SCAN ||
          radio_result->scan_done || n != 4) {
        return RADIO_WMI_FORMAT;
      }
      radio_result->scan_status = read_le32(p);
      radio_result->scan_done = true;
      return radio_result->scan_status ? RADIO_SCAN_FAILED : RADIO_OK;
    case 0x1005:
      // Pinned Linux WMI_CMD_ERROR_EVENT: u16 commandId, u8 errorCode.
      // Preserve the existing terminal error even when fields are truncated.
      radio_result->wmi_command_error_valid = n >= 3;
      radio_result->wmi_command_error_id = n >= 3 ? read_le16(p) : 0;
      radio_result->wmi_command_error_code = n >= 3 ? p[2] : 0;
      return RADIO_WMI_COMMAND_ERROR;
    case 0x100d:
      return RADIO_TARGET_ERROR; /* WMI_ERROR_REPORT_EVENTID */
    default:
      ++radio_result->unknown_events;
      return RADIO_OK;
  }
}
