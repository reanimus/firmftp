/* SPDX-License-Identifier: GPL-3.0-only */
#include "radio.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t u16(const uint8_t *p) {
  return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}

static uint32_t u32(const uint8_t *p) {
  return u16(p) | (uint32_t)u16(p + 2) << 16;
}

static void p16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
}

static void p32(uint8_t *p, uint32_t v) {
  p16(p, (uint16_t)v);
  p16(p + 2, (uint16_t)(v >> 16));
}

typedef struct {
  RadioProfile profile;
  RadioFirmware firmware;
  WifiConfig config;
  SdioResult identity;
  uint8_t blobs[4][8], bmi[16], queue[32][128], address[4], data[4], block[2];
  unsigned direct_calls, direct_fail;
  SdioError direct_error;
  bool verify_uploads;
  unsigned blob_step;
  size_t blob_offset;
  unsigned bmi_at;
  unsigned bmi_size;
  unsigned head;
  unsigned tail;
  unsigned io_calls;
  unsigned writes;
  unsigned ram_writes;
  unsigned uploads;
  unsigned execute;
  unsigned done;
  unsigned scans;
  WifiConfig probe_slots[6];
  WifiConfig hidden_profiles[6];
  bool active_scan, hidden, stale_scan_events, malformed_hidden;
  unsigned hidden_count, probe_writes, fail_probe_write, stall_scan_number;
  unsigned scan_slots[4];
  unsigned disconnects;
  unsigned key_deletes;
  unsigned channel_sets;
  unsigned stream_creates;
  bool fail_data;
  uint32_t clock;
  uint32_t step;
  uint32_t target_version;
  uint32_t board_before;
  bool credit_stall;
  bool response_stall;
  bool htc_stall;
  bool wmi_stall;
  bool channel_stall;
  bool scan_stall;
  bool cancel;
  bool io_error;
  bool wrong_lookahead;
  bool zero_lookahead;
  bool bad_channels;
  bool bad_helper_response;
  bool bad_scan;
  bool malformed_neighbor;
  bool low_credit;
  bool return_credit;
  uint8_t ready[10], ready_flags, ready_endpoint, ready_trailer;
  size_t ready_size;
  bool ready_lookahead_record;
  bool observed_channel_shape;
  uint8_t control_endpoint;
  unsigned network_count;
  bool cancel_in_transfer;
  bool target_fault;
  unsigned status_reads;
} Fake;

static void setup(Fake *f) {
  memset(f, 0, sizeof(*f));
  f->profile = *radio_profile();
  f->step = 1;
  f->network_count = 1;
  f->target_version = f->profile.bmi_version;
  const uint8_t ready[8] = {1, 0, 16, 0, 128, 0, 8, 0};
  memcpy(f->ready, ready, sizeof(ready));
  f->ready_size = sizeof(ready);
  f->control_endpoint = 1;
  f->identity = (SdioResult){.vendor = f->profile.vendor,
                             .device = f->profile.device,
                             .chip_id = f->profile.chip_id,
                             .identity_valid = true,
                             .chip_id_valid = true};
  f->config.ssid_length = 3;
  memcpy(f->config.ssid, "AP!", 3);
  for (unsigned i = 0; i < 4; ++i) {
    f->blobs[i][0] = 0x7f;
    f->blobs[i][1] = 'a';
    f->blobs[i][2] = 'b';
    f->blobs[i][3] = 'c';
    f->firmware.data[i] = f->blobs[i];
    f->firmware.size[i] = f->profile.blobs[i].size = 4;
    assert(radio_sha256(f->blobs[i], 4, f->profile.blobs[i].sha256));
  }
}

static void queue(Fake *f, unsigned ep, const uint8_t *body, size_t size) {
  if (f->tail == 32 && f->head) {
    memmove(f->queue, f->queue + f->head, (f->tail - f->head) * 128);
    f->tail -= f->head;
    f->head = 0;
  }
  assert(f->tail < 32 && size + 6 <= 128);
  uint8_t *p = f->queue[f->tail++];
  memset(p, 0, 128);
  p[0] = (uint8_t)ep;
  p16(p + 2, (uint16_t)size);
  memcpy(p + 6, body, size);
}

static void advertisement(Fake *f,
                          unsigned index,
                          const WifiConfig *name,
                          bool response) {
  uint8_t event[2 + 28 + 2 + 32 + 4] = {0};
  p16(event, 0x1004);
  uint8_t *p = event + 2;
  p16(p, 2412);
  p[2] = response ? 2 : 1;
  p16(p + 4, (uint16_t)-42);
  p[6] = 2;
  p[11] = (uint8_t)(index + 1);
  p16(p + 26, 16);
  p[28] = 0;
  unsigned length = name ? name->ssid_length : 0;
  p[29] = (uint8_t)length;
  if (length) {
    memcpy(p + 30, name->ssid, length);
  }
  p[30 + length] = 48;
  p[31 + length] = 2;
  p[32 + length] = 1;
  if (response && f->malformed_hidden) {
    p[29] = 255;
  }
  queue(f, f->control_endpoint, event, 2 + 28 + 2 + length + 4);
}

static void bss(Fake *f, unsigned index) {
  const WifiConfig visible = {.ssid_length = 3, .ssid = {'A', 'P', '!'}};
  advertisement(f, index, &visible, false);
}

static void hidden_advertisements(Fake *f) {
  for (unsigned i = 0; i < f->hidden_count; ++i) {
    advertisement(f, i, NULL, false);  // A hidden beacon never supplies a name.
    for (unsigned slot = 1; f->active_scan && slot <= 5; ++slot) {
      const WifiConfig *probe = &f->probe_slots[slot];
      const WifiConfig *profile = &f->hidden_profiles[i];
      if (probe->ssid_length == profile->ssid_length &&
          !memcmp(probe->ssid, profile->ssid, profile->ssid_length)) {
        advertisement(f, i, profile, true);
        break;
      }
    }
  }
}

static void check_upload(Fake *fake, const uint8_t *packet, bool compressed) {
  static const unsigned order[] = {3, 2, 1, 3, 0};
  assert(fake->blob_step < sizeof(order) / sizeof(order[0]));
  unsigned blob = order[fake->blob_step];
  assert(compressed == (blob == 1));
  size_t header = compressed ? 8 : 12;
  size_t bytes = u32(packet + (compressed ? 4 : 8));
  assert(bytes && bytes <= 244 && !(bytes % 4));
  size_t length = fake->firmware.size[blob];
  size_t remaining = length - fake->blob_offset;
  size_t original = bytes < remaining ? bytes : remaining;
  if (!compressed) {
    uint32_t base = blob == 2   ? fake->profile.helper_load
                    : blob == 0 ? fake->profile.dataset_load
                                : fake->profile.main_load;
    assert(u32(packet + 4) == base + fake->blob_offset);
  }
  assert(!memcmp(packet + header,
                 fake->firmware.data[blob] + fake->blob_offset,
                 original));
  for (size_t i = original; i < bytes; ++i) {
    assert(packet[header + i] == 0);
  }
  fake->blob_offset += original;
  if (fake->blob_offset == length) {
    ++fake->blob_step;
    fake->blob_offset = 0;
  }
}

static SdioError transfer(
    void *ctx, bool write, uint32_t address, uint8_t *p, size_t size) {
  Fake *f = ctx;
  ++f->io_calls;
  f->clock += f->step;
  if (f->io_error || f->cancel_in_transfer) {
    return f->cancel_in_transfer ? SDIO_CANCELLED : SDIO_DATA_TIMEOUT;
  }
  assert(size && size <= 512);
  if (write) {
    ++f->writes;
  }
  if (address == 0x47d && write) {
    assert(size == 3);
    memcpy(f->address + 1, p, 3);
    return SDIO_OK;
  }
  if (address == 0x47c && write) {
    assert(size == 1);
    f->address[0] = p[0];
    return SDIO_OK;
  }
  if (address == 0x479 && write) {
    assert(size == 3);
    memcpy(f->address + 1, p, 3);
    return SDIO_OK;
  }
  if (address == 0x478 && write) {
    assert(size == 1);
    f->address[0] = p[0];
    assert(u32(f->address) == f->profile.hi + 0x300 && u32(f->data) == 2);
    return SDIO_OK;
  }
  if (address == 0x474) {
    assert(size == 4);
    if (write) {
      memcpy(f->data, p, 4);
    } else {
      uint32_t at = u32(f->address), value = 0;
      if (at == f->profile.hi + 0x58) {
        value = f->done ? 1 : f->board_before;
      } else if (at == f->profile.hi + 0x54) {
        value = f->profile.hi + 0xe00;
      } else if (at == f->profile.hi + 0xe10) {
        value = 0x60000001;
      } else if (at == f->profile.hi) {
        value = f->profile.hi + 0x300;
      } else {
        assert(0);
      }
      p32(p, value);
    }
    return SDIO_OK;
  }
  if (address == 0x450 && !write) {
    memset(p, 0, size);
    p[0] = !f->credit_stall;
    return SDIO_OK;
  }
  if (address == 0x405 && !write) {
    memset(p, 0, size);
    p[0] = (f->bmi_at < f->bmi_size && !f->response_stall);
    return SDIO_OK;
  }
  if (address == 0x400 && !write) {
    ++f->status_reads;
    assert(size == 16);
    memset(p, 0, size);
    p[3] = f->target_fault;
    if (f->head < f->tail && !f->htc_stall) {
      p[0] = 1;
      p[5] = 1;
      memcpy(p + 8, f->queue[f->head], 4);
      if (f->wrong_lookahead) {
        p[8] ^= 1;
      }
      if (f->zero_lookahead) {
        memset(p + 8, 0, 4);
      }
    }
    return SDIO_OK;
  }
  assert(address == 0x1000 - size);
  if (!f->done) {
    if (!write) {
      assert(f->bmi_at + size <= f->bmi_size);
      memcpy(p, f->bmi + f->bmi_at, size);
      f->bmi_at += (unsigned)size;
      return SDIO_OK;
    }
    uint32_t cmd = u32(p);
    f->bmi_at = f->bmi_size = 0;
    if (cmd == 8) {
      assert(size == 4);
      p32(f->bmi, UINT32_MAX);
      p32(f->bmi + 4, 12);
      p32(f->bmi + 8, f->target_version);
      p32(f->bmi + 12, 2);
      f->bmi_size = 16;
    } else if (cmd == 6) {
      p32(f->bmi, 0);
      f->bmi_size = 4;
    } else if (cmd == 7) {
      assert(size == 12);
      ++f->ram_writes;
    } else if (cmd == 3) {
      assert(size == 12 + u32(p + 8));
      ++f->ram_writes;
      if (f->verify_uploads && u32(p + 4) != f->profile.hi &&
          u32(p + 4) != f->profile.hi + 0x18 &&
          u32(p + 4) != f->profile.hi + 0x6c &&
          u32(p + 4) != f->profile.hi + 0x74) {
        check_upload(f, p, false);
      }
      f->uploads += u32(p + 8);
    } else if (cmd == 4) {
      assert(size == 12 && u32(p + 4) == 0x927000 && u32(p + 8) == 0x527000);
      ++f->execute;
      p32(f->bmi, 0);
      if (!f->bad_helper_response) {
        f->bmi_size = 4;
      }
    } else if (cmd == 13) {
      assert(size == 8 && (u32(p + 4) == 0x524c00 || !u32(p + 4)));
    } else if (cmd == 14) {
      assert(size == 8 + u32(p + 4));
      if (f->verify_uploads) {
        check_upload(f, p, true);
      }
      f->uploads += u32(p + 4);
    } else if (cmd == 1) {
      assert(size == 4);
      ++f->done;
      if (f->low_credit) {
        f->ready[2] = 1;
      }
      if (f->ready_lookahead_record) {
        // Synthetic ignored lookahead trailer; M2-002 logged the
        // header and READY fields, not these trailer bytes.
        uint8_t ready[16] = {0};
        assert(f->ready_size == 8);
        memcpy(ready, f->ready, 8);
        ready[8] = 2;
        ready[9] = 6;
        queue(f, f->ready_endpoint, ready, sizeof(ready));
      } else {
        queue(f, f->ready_endpoint, f->ready, f->ready_size);
      }
      f->queue[f->tail - 1][1] = f->ready_flags;
      f->queue[f->tail - 1][4] = f->ready_trailer;
    } else {
      assert(0);
    }
    return SDIO_OK;
  }
  if (!write) {
    assert(size == 128 && f->head < f->tail);
    memcpy(p, f->queue[f->head++], 128);
    return SDIO_OK;
  }
  if (p[0] ==
      2) { /* Independent check of data endpoint, block padding and payload. */
    if (f->fail_data) {
      return SDIO_DATA_TIMEOUT;
    }
    if (u16(p + 2) == 2) {
      assert(size == 128 && p[1] == 1 && !p[4] && !p[5] && !p[6] && p[7] == 2);
      for (size_t i = 8; i < size; ++i) {
        assert(!p[i]);
      }
      return SDIO_OK;
    }
    assert(size == 256 && p[1] == 1 && u16(p + 2) == 145 && !p[4] && !p[5]);
    for (unsigned i = 0; i < 145; ++i) {
      assert(p[6 + i] == (uint8_t)i);
    }
    for (unsigned i = 151; i < 256; ++i) {
      assert(!p[i]);
    }
    return SDIO_OK;
  }
  assert(size == 128);
  unsigned ep = p[0], length = u16(p + 2);
  const uint8_t *body = p + 6;
  for (unsigned i = length + 6; i < size; ++i) {
    assert(p[i] == 0); /* Never transmit stale RAM padding. */
  }
  if (!ep) {
    unsigned cmd = u16(body);
    if (cmd == 2) {
      assert(length == 8);
      unsigned id = u16(body + 2);
      assert(id >= 0x100 && id <= 0x104);
      uint8_t reply[10] = {3, 0};
      p16(reply + 2, (uint16_t)id);
      reply[5] = (uint8_t)(id - 0xff);
      if (id == 0x100) {
        reply[5] = f->control_endpoint;
      }
      p16(reply + 6, 1536);
      queue(f, 0, reply, 10);
    } else {
      assert(cmd == 4 && length == 2);
      if (!f->wmi_stall) {
        uint8_t ready[18] = {1, 0x10, 2, 3, 4, 5, 6, 7, 2, 0};
        p32(ready + 10, 0x2300006f);
        p16(ready + 14, 2);
        p16(ready + 16, 2);
        queue(f, f->control_endpoint, ready, 18);
      }
    }
  } else {
    assert(ep == f->control_endpoint && p[1] == 1);
    unsigned cmd = u16(body);
    if (cmd == 0x0e) {
      assert(length == 2);
      if (!f->channel_stall) {
        uint8_t channels[32] = {0x0e, 0, 0, 1};
        unsigned count = f->observed_channel_shape ? 13 : 1;
        channels[3] = (uint8_t)count;
        for (unsigned i = 0; i < count; ++i) {
          p16(channels + 4 + 2 * i, (uint16_t)(2412 + 5 * i));
        }
        if (f->bad_channels) {
          p16(channels + 4, 999);
        }
        // M2-004 count/size observed; frequencies and surplus word synthetic.
        if (f->observed_channel_shape) {
          p16(channels + 30, 2484);
        }
        queue(f,
              f->control_endpoint,
              channels,
              4 + 2 * count + (f->observed_channel_shape ? 2 : 0));
      }
    } else if (cmd == 7) {
      unsigned count = f->observed_channel_shape ? 13 : 1;
      assert(length == 20 + 2 * count && u32(body + 2) == 1 &&
             body[19] == count);
      for (unsigned i = 0; i < count; ++i) {
        assert(u16(body + 20 + 2 * i) == 2412 + 5 * i);
      }
      if (f->hidden && f->scans < 4) {
        for (unsigned slot = 1; slot <= 5; ++slot) {
          f->scan_slots[f->scans] += !!f->probe_slots[slot].ssid_length;
        }
        assert(!f->probe_slots[0].ssid_length);
      }
      ++f->scans; /* Surplus word is never included in the scan list. */
      if (!f->scan_stall && f->scans != f->stall_scan_number) {
        if (f->malformed_neighbor) {
          bss(f, 99);
          // Corrupt the SSID IE length inside otherwise valid HTC/WMI framing.
          f->queue[f->tail - 1][6 + 2 + 29] = 255;
        }
        if (f->hidden) {
          hidden_advertisements(f);
        } else {
          for (unsigned i = 0; i < f->network_count; ++i) {
            bss(f, i);
          }
        }
        uint8_t complete[6] = {0x0a, 0x10};
        p32(complete + 2, f->bad_scan ? 1 : 0);
        queue(f, f->control_endpoint, complete, 6);
        if (f->stale_scan_events) {
          queue(f, f->control_endpoint, complete, 6);
          bss(f, 99);
        }
      }
    } else if (cmd == 0x0a) {
      assert(length == 37 && body[2] <= 5 && body[3] <= 1 && body[4] <= 32);
      assert(body[3] ? (body[2] && body[4]) : !body[4]);
      for (unsigned i = body[4]; i < 32; ++i) {
        assert(!body[5 + i]);
      }
      if (++f->probe_writes == f->fail_probe_write) {
        return SDIO_CANCELLED;
      }
      WifiConfig *probe = &f->probe_slots[body[2]];
      memset(probe, 0, sizeof(*probe));
      probe->ssid_length = body[4];
      memcpy(probe->ssid, body + 5, body[4]);
    } else if (cmd == 8) {
      assert(length == 22 && u16(body + 10) == 200);
      f->active_scan = (body[13] & 4) != 0;
      assert(body[13] == (f->active_scan ? 0x14 : 0x10));
      assert(u16(body + 16) == (f->active_scan ? 3 : 0));
      assert(!u16(body + 8) && !u16(body + 14));
    } else if (cmd == 9) {
      assert(length == 10 && body[2] == 1);
    } else if (cmd == 5) {
      uint8_t expected[63] = {[8] = 0x88, [9] = 0x13, [61] = 0xff};
      assert(length == 65 && !memcmp(body + 2, expected, sizeof(expected)));
      ++f->stream_creates;
    } else if (cmd == 3) {
      assert(length == 2);
      ++f->disconnects;
    } else if (cmd == 0x17) {
      assert(length == 3 && body[2] == f->key_deletes % 4);
      ++f->key_deletes;
    } else if (cmd == 0x11) {
      unsigned count = f->observed_channel_shape ? 13 : 1;
      assert(length == 6 + 2 * count && !body[2] && !body[3] && body[4] == 2 &&
             body[5] == count);
      assert(f->key_deletes == 4 * f->disconnects);
      for (unsigned i = 0; i < count; ++i) {
        assert(u16(body + 6 + 2 * i) == 2412 + 5 * i);
      }
      ++f->channel_sets;
    } else if (cmd == 0x47) {
      assert(length == 6 && !u32(body + 2));
    } else {
      assert(0);
    }
    if (f->return_credit) {
      const uint8_t report[4] = {1, 2, f->control_endpoint, 1};
      queue(f, f->control_endpoint, report, 4);
      uint8_t *packet = f->queue[f->tail - 1];
      packet[1] = 2;
      packet[4] = 4;
    }
  }
  return SDIO_OK;
}

static SdioError direct(void *ctx, bool write, uint32_t address, uint8_t *v) {
  Fake *f = ctx;
  assert(address == 0x110 || address == 0x111);
  if (++f->direct_calls == f->direct_fail) {
    return f->direct_error;
  }
  if (write) {
    f->block[address - 0x110] = *v;
  } else {
    *v = f->block[address - 0x110];
  }
  return SDIO_OK;
}

static uint32_t clock_ticks(void *ctx) {
  return ((Fake *)ctx)->clock;
}

static bool cancelled(void *ctx) {
  return ((Fake *)ctx)->cancel;
}

static RadioError run(Fake *f, RadioTransport *r) {
  SdioLink link = {
      f, transfer, direct, clock_ticks, cancelled, 1, NULL, NULL, NULL};
  return radio_run(
      r, &link, &f->identity, &f->profile, &f->firmware, &f->config, NULL);
}

static void observe(void *ctx, const uint8_t *p, size_t n) {
  unsigned *counts = ctx;
  assert(n >= 2);
  if (u16(p) == 0x1001) {
    ++counts[0];
  }
  if (u16(p) == 0x1004) {
    ++counts[1];
  }
  if (u16(p) == 0x100a) {
    ++counts[2];
  }
}

static bool begin_service(void *ctx, uint32_t ms) {
  (void)ctx;
  return ms == 0 || ms == 900000;
}

static void service_tests(void) {
  Fake f;
  RadioTransport r;
  setup(&f);
  f.clock = UINT32_MAX - 10000;
  SdioLink link = {&f,
                   transfer,
                   direct,
                   clock_ticks,
                   cancelled,
                   1,
                   begin_service,
                   NULL,
                   NULL};
  assert(
      radio_run(
          &r, &link, &f.identity, &f.profile, &f.firmware, &f.config, NULL) ==
      RADIO_OK);
  assert(!radio_begin_service(&r, 900001));
  r.result.scan_done = false;
  assert(!radio_begin_service(&r, 900000));
  r.result.scan_done = true;
  assert(radio_begin_service(&r, 900000) && !radio_begin_service(&r, 900000));
  uint8_t ep;
  const uint8_t *p;
  size_t n;
  f.clock = r.service_start + 600000;
  assert(radio_receive(&r, 1, &ep, &p, &n) == RADIO_HTC_TIMEOUT);
  f.clock = r.service_start + 900000;
  assert(radio_receive(&r, 1, &ep, &p, &n) == RADIO_SESSION_TIMEOUT);
  setup(&f);
  assert(
      radio_run(
          &r, &link, &f.identity, &f.profile, &f.firmware, &f.config, NULL) ==
      RADIO_OK);
  f.clock = r.started + RADIO_SESSION_MS;
  assert(!radio_begin_service(
      &r, 900000)); /* Expired bootstrap cannot be revived. */
}

static void rescan_tests(void) {
  Fake f;
  RadioTransport r;
  setup(&f);
  f.return_credit = true;
  f.observed_channel_shape = true;
  SdioLink link = {&f,
                   transfer,
                   direct,
                   clock_ticks,
                   cancelled,
                   1,
                   begin_service,
                   NULL,
                   NULL};
  assert(
      radio_run(
          &r, &link, &f.identity, &f.profile, &f.firmware, &f.config, NULL) ==
      RADIO_OK);
  assert(radio_rescan(&r, &f.config, NULL, NULL, NULL) == RADIO_ARGUMENT);
  assert(radio_begin_service(&r, 900000));
  unsigned writes = f.ram_writes, uploaded = f.uploads;
  uint32_t start = r.service_start;
  uint8_t stale[8] = {0};
  queue(&f, 2, stale, sizeof(stale));
  bss(&f, 9);
  uint8_t complete[6] = {0x0a, 0x10};
  queue(&f, f.control_endpoint, complete, sizeof(complete));
  unsigned observed[3] = {0};
  assert(radio_rescan(&r, &f.config, observe, observed, NULL) == RADIO_OK);
  assert(!r.recovering && r.recovery_discarded == 1 &&
         r.result.target_count == 1);
  assert(observed[0] == 0 && observed[1] == 1 && observed[2] == 1);
  for (unsigned i = 0; i < 16; ++i) {
    f.network_count = 0;
    assert(radio_rescan(&r, &f.config, observe, observed, NULL) ==
           RADIO_NO_NETWORKS);
    assert(!r.result.ap_count && !r.result.target_count);
  }
  f.network_count = 1;
  assert(radio_rescan(&r, &f.config, observe, observed, NULL) == RADIO_OK);
  assert(f.scans == 19 && f.disconnects == 18 && f.key_deletes == 72 &&
         f.channel_sets == 18);
  assert(f.ram_writes == writes && f.uploads == uploaded && f.done == 1 &&
         f.execute == 1);
  assert(r.service_start ==
         start); /* Live transport/session deadline is retained. */
  f.scan_stall = true;
  assert(radio_rescan(&r, &f.config, NULL, NULL, NULL) == RADIO_SCAN_TIMEOUT);
  assert(!r.recovering);
  unsigned calls = f.io_calls;
  assert(radio_rescan(&r, &f.config, NULL, NULL, NULL) == RADIO_ARGUMENT &&
         calls == f.io_calls);
  setup(&f);
  f.return_credit = true;
  assert(
      radio_run(
          &r, &link, &f.identity, &f.profile, &f.firmware, &f.config, NULL) ==
      RADIO_OK);
  assert(radio_begin_service(&r, 900000));
  f.cancel = true;
  calls = f.io_calls;
  assert(radio_rescan(&r, &f.config, NULL, NULL, NULL) == RADIO_CANCELLED &&
         calls == f.io_calls);
  setup(&f);
  f.return_credit = true;
  assert(
      radio_run(
          &r, &link, &f.identity, &f.profile, &f.firmware, &f.config, NULL) ==
      RADIO_OK);
  assert(radio_begin_service(&r, 900000));
  const uint8_t malformed[3] = {0x0a, 0x10, 0};
  queue(&f, 0, malformed, sizeof(malformed));
  assert(radio_rescan(&r, &f.config, NULL, NULL, NULL) == RADIO_HTC_FORMAT &&
         !r.recovering);
}

static void persistent_scan_tests(void) {
  Fake f;
  RadioTransport r;
  setup(&f);
  f.return_credit = true;
  f.network_count = 0;
  SdioLink link = {&f,
                   transfer,
                   direct,
                   clock_ticks,
                   cancelled,
                   1,
                   begin_service,
                   NULL,
                   NULL};
  assert(
      radio_run(
          &r, &link, &f.identity, &f.profile, &f.firmware, &f.config, NULL) ==
      RADIO_NO_NETWORKS);
  assert(radio_begin_service(&r, 0));
  unsigned uploads = f.uploads;
  for (unsigned i = 0; i < 100; ++i) {
    f.clock += 3600000;
    assert(radio_rescan(&r, &f.config, NULL, NULL, NULL) == RADIO_NO_NETWORKS);
  }
  f.clock = UINT32_MAX - 5000;
  f.network_count = 1;
  assert(radio_rescan(&r, &f.config, NULL, NULL, NULL) == RADIO_OK);
  assert(f.uploads == uploads && r.service_active && !r.service_ms);
  // Saved-profile selection is outside the transport: empty SSID scans still
  // report events. The application resolves AP_UNCONFIGURED after observing
  // its own profile set, then continues the same live transport.
  WifiConfig wildcard = {0};
  unsigned observed[3] = {0};
  assert(radio_rescan(&r, &wildcard, observe, observed, NULL) ==
         RADIO_AP_UNCONFIGURED);
  assert(observed[1] && observed[2]);
  r.result.error = RADIO_AP_NOT_FOUND;
  f.network_count = 0;
  assert(radio_rescan(&r, &wildcard, observe, observed, NULL) ==
         RADIO_NO_NETWORKS);
  f.network_count = 1;
  assert(radio_rescan(&r, &wildcard, observe, observed, NULL) ==
         RADIO_AP_UNCONFIGURED);
  r.result.error = RADIO_OK;
  assert(f.uploads == uploads && r.service_active);
  f.cancel = true;
  assert(radio_rescan(&r, &f.config, NULL, NULL, NULL) == RADIO_CANCELLED);
}

static void malformed_scan_observations(void) {
  Fake f;
  RadioTransport r;
  setup(&f);
  f.malformed_neighbor = true;
  f.return_credit = true;
  unsigned counts[3] = {0};
  SdioLink link = {&f,
                   transfer,
                   direct,
                   clock_ticks,
                   cancelled,
                   1,
                   begin_service,
                   NULL,
                   NULL};
  assert(radio_run_observed(&r,
                            &link,
                            &f.identity,
                            &f.profile,
                            &f.firmware,
                            &f.config,
                            NULL,
                            observe,
                            counts,
                            NULL) == RADIO_OK);
  assert(counts[0] == 1 && counts[1] == 1 && counts[2] == 1);
  assert(r.result.rejected_bss == 1 && r.result.ap_count == 1);
  assert(radio_begin_service(&r, 0));
  assert(radio_rescan(&r, &f.config, observe, counts, NULL) == RADIO_OK);
  assert(counts[0] == 1 && counts[1] == 2 && counts[2] == 2 &&
         r.result.rejected_bss == 1 && r.result.ap_count == 1);
  f.network_count = 0;
  assert(radio_rescan(&r, &f.config, observe, counts, NULL) ==
         RADIO_NO_NETWORKS);
  assert(counts[1] == 2 && counts[2] == 3 && r.result.rejected_bss == 1);
}

static void observed_session(void) {
  Fake f;
  RadioTransport r;
  setup(&f);
  unsigned counts[3] = {0};
  SdioLink link = {
      &f, transfer, direct, clock_ticks, cancelled, 1, NULL, NULL, NULL};
  assert(radio_run_observed(&r,
                            &link,
                            &f.identity,
                            &f.profile,
                            &f.firmware,
                            &f.config,
                            NULL,
                            observe,
                            counts,
                            NULL) == RADIO_OK);
  assert(counts[0] == 1 && counts[1] == 1 && counts[2] == 1);
  unsigned before = f.io_calls;
  r.result.credit_available = 0;
  assert(radio_control_try(&r, 3, NULL, 0) == RADIO_HTC_CREDITS &&
         f.io_calls == before);
  r.result.credit_available = 1;
  f.io_error = true;
  assert(radio_control_try(&r, 3, NULL, 0) ==
         RADIO_IO); /* Failed TX cannot consume credits. */
  assert(r.result.credit_available == 1);
  for (size_t i = 0; i < sizeof(r.tx); ++i) {
    assert(!r.tx[i]); /* No retained WMI/key copy on failure. */
  }
  uint8_t ep;
  const uint8_t *p;
  size_t n;
  f.io_error = false;
  assert(radio_receive(&r, 20, &ep, &p, &n) == RADIO_HTC_TIMEOUT);
  assert(radio_receive(&r, 0, &ep, &p, &n) == RADIO_ARGUMENT);
  assert(radio_control_try(&r, 3, NULL, 1) == RADIO_ARGUMENT);
  r.best_effort_stream = true;  // This test isolates packet/credit validation.
  uint8_t data[145];
  for (unsigned i = 0; i < sizeof(data); ++i) {
    data[i] = (uint8_t)i;
  }
  before = f.io_calls;
  r.result.credit_available = 0;
  assert(radio_data_try(&r, 2, data, sizeof(data)) == RADIO_HTC_CREDITS &&
         f.io_calls == before);
  assert(radio_data_try(&r, 1, data, sizeof(data)) == RADIO_HTC_SERVICE &&
         f.io_calls == before);
  assert(radio_data_try(&r, 2, data, 1537) == RADIO_ARGUMENT &&
         f.io_calls == before);
  assert(radio_data_try(&r, 2, data, 23) == RADIO_ARGUMENT &&
         f.io_calls == before);
  r.result.credit_available = 2;
  f.io_error = true;
  assert(radio_data_try(&r, 2, data, sizeof(data)) == RADIO_IO &&
         r.result.credit_available == 2);
  f.io_error = false;
  assert(!radio_data_try(&r, 2, data, sizeof(data)) &&
         !r.result.credit_available);
  assert(r.result.endpoints[2].debt == 2);
  before = f.io_calls;
  assert(radio_data_try(&r, 2, (uint8_t[]){0, 0}, 2) == RADIO_ARGUMENT &&
         f.io_calls == before);
  assert(radio_data_try(&r, 2, (uint8_t[]){1, 2}, 2) == RADIO_ARGUMENT &&
         f.io_calls == before);
  r.result.credit_available = 1;
  assert(!radio_data_try(&r, 2, (uint8_t[]){0, 2}, 2) &&
         !r.result.credit_available);
  assert(r.result.endpoints[2].debt == 3);
}

static void firmware_versions(void) {
  Fake f;
  setup(&f);
  static uint8_t main_firmware[43000];
  memset(main_firmware, 'Q', sizeof(main_firmware));
  main_firmware[0] = 0xff;
  const size_t sizes[] = {41043, 41056, 42072, 42105, 42114, 42475, 43000};
  f.firmware.data[1] = main_firmware;
  for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
    uint8_t checked, mismatches;
    uint32_t expanded;
    f.firmware.size[1] = sizes[i];
    assert(radio_verify_firmware(
               &f.profile, &f.firmware, &checked, &mismatches) == RADIO_OK);
    assert(checked == 4 && mismatches == 2);
    assert(radio_lz_size(main_firmware, sizes[i], 128 * 1024, &expanded));
  }
}

static void integration(void) {
  Fake f;
  RadioTransport r;
  setup(&f);
  assert(run(&f, &r) == RADIO_OK);
  assert(r.result.firmware_mismatch_mask == 0 && r.result.verified_blobs == 4);
  assert(r.result.htc_ready && r.result.wmi_ready && r.result.scan_done &&
         r.result.target_count == 1);
  assert(f.execute == 1 && f.done == 1 && f.scans == 1 &&
         r.result.upload_bytes == 20);
  assert(r.result.ap_count == 1 && r.result.aps[0].rssi == -42 &&
         r.result.aps[0].security == 3);
  setup(&f);
  f.blobs[0][1] ^= 1;
  assert(run(&f, &r) == RADIO_OK && r.result.verified_blobs == 4 &&
         r.result.firmware_mismatch_mask == 1 && f.io_calls);
  setup(&f);
  f.firmware.size[1] = 3;
  assert(run(&f, &r) == RADIO_OK && r.result.firmware_mismatch_mask == 2);
  setup(&f);
  memset(f.blobs[1], 0x7f, 4);
  assert(run(&f, &r) == RADIO_FIRMWARE_FORMAT && !f.io_calls);
  setup(&f);
  f.firmware.size[1] = 43001;
  assert(run(&f, &r) == RADIO_FIRMWARE_SIZE && !f.io_calls);
  setup(&f);
  f.firmware.size[3] = 0;
  assert(run(&f, &r) == RADIO_FIRMWARE_SIZE && !f.io_calls);
  setup(&f);
  f.identity.chip_id++;
  assert(run(&f, &r) == RADIO_UNSUPPORTED && !f.io_calls);
  setup(&f);
  f.target_version++;
  assert(run(&f, &r) == RADIO_UNSUPPORTED && !f.ram_writes);
  setup(&f);
  f.board_before = 1;
  assert(run(&f, &r) == RADIO_NOT_COLD && !f.ram_writes);
  setup(&f);
  f.credit_stall = true;
  assert(run(&f, &r) == RADIO_BMI_CREDIT_TIMEOUT && !f.ram_writes);
  setup(&f);
  f.response_stall = true;
  assert(run(&f, &r) == RADIO_BMI_RESPONSE_TIMEOUT && !f.ram_writes);
  setup(&f);
  f.bad_helper_response = true;
  assert(run(&f, &r) == RADIO_BMI_RESPONSE_TIMEOUT && !f.done);
  setup(&f);
  f.htc_stall = true;
  assert(run(&f, &r) == RADIO_HTC_TIMEOUT && !f.scans);
  setup(&f);
  f.wrong_lookahead = true;
  assert(run(&f, &r) == RADIO_HTC_FORMAT);
  setup(&f);
  f.zero_lookahead = true;
  assert(run(&f, &r) == RADIO_HTC_FORMAT);
  setup(&f);
  f.wmi_stall = true;
  assert(run(&f, &r) == RADIO_WMI_TIMEOUT && !f.scans);
  setup(&f);
  f.channel_stall = true;
  assert(run(&f, &r) == RADIO_WMI_TIMEOUT && !f.scans);
  setup(&f);
  f.bad_channels = true;
  assert(run(&f, &r) == RADIO_CHANNEL_LIST && !f.scans);
  assert(r.result.channel.check == RADIO_CHANNEL_CHECK_FREQUENCY &&
         r.result.channel.header_valid && r.result.channel.entry_valid &&
         r.result.channel.frequency == 999);
  setup(&f);
  f.scan_stall = true;
  assert(run(&f, &r) == RADIO_SCAN_TIMEOUT);
  setup(&f);
  f.network_count = 0;
  assert(run(&f, &r) == RADIO_NO_NETWORKS);
  setup(&f);
  f.bad_scan = true;
  assert(run(&f, &r) == RADIO_SCAN_FAILED);
  setup(&f);
  f.config.ssid[0] = 'x';
  assert(run(&f, &r) == RADIO_AP_NOT_FOUND);
  setup(&f);
  f.config.ssid_length = 0;
  assert(run(&f, &r) == RADIO_AP_UNCONFIGURED);
  setup(&f);
  f.cancel = true;
  assert(run(&f, &r) == RADIO_CANCELLED && !f.io_calls);
  setup(&f);
  f.io_error = true;
  assert(run(&f, &r) == RADIO_IO);
  setup(&f);
  f.cancel_in_transfer = true;
  assert(run(&f, &r) == RADIO_CANCELLED);
  setup(&f);
  f.clock = UINT32_MAX - 100;
  assert(run(&f, &r) == RADIO_OK); /* Timer wrap. */
  setup(&f);
  f.step = 10000;
  assert(run(&f, &r) == RADIO_SESSION_TIMEOUT && !f.execute);
  setup(&f);
  f.low_credit = true;
  assert(run(&f, &r) == RADIO_HTC_CREDITS && !f.scans);
  setup(&f);
  f.low_credit = f.return_credit = true;
  assert(run(&f, &r) == RADIO_OK && r.result.credit_returned >= 4);
}

// Synthetic candidates for M2-001's otherwise indistinguishable first-message
// rejection. These are not copies of a hardware packet (none was logged).
static void htc_diagnostics(void) {
  Fake f;
  RadioTransport r;
  setup(&f);
  f.wrong_lookahead = true;
  assert(run(&f, &r) == RADIO_HTC_FORMAT &&
         r.result.htc.check == RADIO_HTC_CHECK_LOOKAHEAD_MATCH);
  assert(r.result.htc.header_valid && r.result.htc.header == 0x00080000 &&
         r.result.htc.lookahead == 0x00080001 && !r.result.htc.control_valid);
  setup(&f);
  f.zero_lookahead = true;
  assert(run(&f, &r) == RADIO_HTC_FORMAT &&
         r.result.htc.check == RADIO_HTC_CHECK_LOOKAHEAD);
  assert(!r.result.htc.header_valid && !r.result.htc.ready_valid);
  setup(&f);
  f.ready_flags = 0x80;
  assert(run(&f, &r) == RADIO_HTC_FORMAT &&
         r.result.htc.check == RADIO_HTC_CHECK_HEADER);
  assert(r.result.htc.header == 0x00088000 && !r.result.htc.ready_valid);
  setup(&f);
  f.ready_endpoint = 1;
  assert(run(&f, &r) == RADIO_HTC_FORMAT &&
         r.result.htc.check == RADIO_HTC_CHECK_ENDPOINT);
  assert(!r.result.htc.control_valid && !r.result.htc.ready_valid);
  setup(&f);
  f.ready_flags = 2;
  f.ready_trailer = 9;
  assert(run(&f, &r) == RADIO_HTC_FORMAT &&
         r.result.htc.check == RADIO_HTC_CHECK_TRAILER);
  assert(r.result.htc.control[0] == 9 && !r.result.htc.ready_valid);
  for (size_t n = 1; n < 8; ++n) {
    setup(&f);
    f.ready_size = n;
    assert(run(&f, &r) == RADIO_HTC_FORMAT &&
           r.result.htc.check == RADIO_HTC_CHECK_READY_LENGTH);
    assert(r.result.htc.payload_bytes == n && !r.result.htc.ready_valid);
    assert(r.result.htc.control_valid == (n >= 2));
  }
  setup(&f);
  f.ready_size = 10;
  f.ready[8] = 1;
  assert(run(&f, &r) == RADIO_HTC_FORMAT &&
         r.result.htc.check == RADIO_HTC_CHECK_READY_LENGTH);
  assert(r.result.htc.payload_bytes == 10 && r.result.htc.ready_valid &&
         r.result.htc.ready_credits == 16 &&
         r.result.htc.ready_credit_size == 128 &&
         r.result.htc.ready_endpoints == 8 && !r.result.htc_ready &&
         !r.result.tx_packets);
  setup(&f);
  p16(f.ready, 0x1001); /* Never treat a WMI body as READY metadata. */
  assert(run(&f, &r) == RADIO_HTC_FORMAT &&
         r.result.htc.check == RADIO_HTC_CHECK_READY_ID);
  assert(r.result.htc.control_valid && r.result.htc.control_id == 0x1001 &&
         !r.result.htc.ready_valid && !r.result.htc.ready_credits);
  const uint16_t bad_credits[] = {0, 256},
                 bad_sizes[] = {0, RADIO_PACKET_MAX + 1};
  const uint8_t bad_endpoints[] = {0, 5};
  for (unsigned i = 0; i < 2; ++i) {
    setup(&f);
    p16(f.ready + 2, bad_credits[i]);
    assert(run(&f, &r) == RADIO_HTC_FORMAT &&
           r.result.htc.check == RADIO_HTC_CHECK_READY_CREDITS);
    assert(r.result.htc.ready_valid &&
           r.result.htc.ready_credits == bad_credits[i]);
    setup(&f);
    p16(f.ready + 4, bad_sizes[i]);
    assert(run(&f, &r) == RADIO_HTC_FORMAT &&
           r.result.htc.check == RADIO_HTC_CHECK_READY_CREDIT_SIZE);
    assert(r.result.htc.ready_credit_size == bad_sizes[i]);
    setup(&f);
    f.ready[6] = bad_endpoints[i];
    assert(run(&f, &r) == RADIO_HTC_FORMAT &&
           r.result.htc.check == RADIO_HTC_CHECK_READY_ENDPOINTS);
    assert(r.result.htc.ready_endpoints == bad_endpoints[i] &&
           !r.result.tx_packets && !f.scans);
  }
  setup(&f);
  assert(run(&f, &r) == RADIO_OK);
  assert(r.result.htc.check == RADIO_HTC_CHECK_NONE &&
         !r.result.htc.control_valid && !r.result.htc.ready_valid &&
         !r.result.htc.ready_credits);
  assert(!strcmp(radio_htc_check_name(RADIO_HTC_CHECK_READY_LENGTH),
                 "READY_LENGTH"));
  assert(!strcmp(radio_htc_check_name((RadioHtcCheck)999), "UNKNOWN"));
}

static void endpoint_capacity(void) {
  Fake f;
  RadioTransport r;
  // READY values observed in M2-002. The trailer remains synthetic.
  setup(&f);
  p16(f.ready + 2, 10);
  p16(f.ready + 4, 1544);
  f.ready[6] = 22;
  f.ready_lookahead_record = true;
  f.ready_flags = 2;
  f.ready_trailer = 8;
  assert(run(&f, &r) == RADIO_OK);
  assert(u32(f.queue[0]) == 0x00100200 && r.result.max_endpoints == 22 &&
         r.result.credit_total == 10 && r.result.credit_size == 1544 &&
         f.scans == 1);
  const uint8_t capacities[] = {6, 8, 9, 22, 255};
  for (unsigned i = 0; i < sizeof(capacities); ++i) {
    setup(&f);
    f.ready[6] = capacities[i];
    assert(run(&f, &r) == RADIO_OK && r.result.max_endpoints == capacities[i]);
  }
  setup(&f);
  f.ready[6] = 22;
  f.control_endpoint = RADIO_ENDPOINTS - 1;
  assert(run(&f, &r) == RADIO_OK &&
         r.result.control_endpoint == RADIO_ENDPOINTS - 1);
  const uint8_t rejected[] = {0, RADIO_ENDPOINTS, 21, 22, 255};
  for (unsigned i = 0; i < sizeof(rejected); ++i) {
    setup(&f);
    f.ready[6] = 22;
    f.control_endpoint = rejected[i];
    assert(run(&f, &r) == RADIO_HTC_SERVICE &&
           r.result.htc.check == RADIO_HTC_CHECK_SERVICE);
    assert(r.result.htc_ready && !r.result.wmi_ready && !f.scans);
    assert(r.result.htc.service_valid && r.result.htc.service_id == 0x100 &&
           r.result.htc.service_endpoint == rejected[i] &&
           r.result.htc.service_max_message == 1536);
    for (unsigned ep = 1; ep < RADIO_ENDPOINTS; ++ep) {
      assert(!r.result.endpoints[ep].service);
    }
  }
  setup(&f);
  f.ready[6] = 6;
  f.control_endpoint = 6; /* In local table, outside target limit. */
  assert(run(&f, &r) == RADIO_HTC_SERVICE && !f.scans);
  setup(&f);
  f.ready[6] = 22;
  f.control_endpoint = 2; /* Next service reuses endpoint 2. */
  assert(run(&f, &r) == RADIO_HTC_SERVICE && !f.scans);
}

// Synthetic 14-channel body: its size matches M2-003's log, but its contents
// were not captured. Exercise competing explanations without choosing one.
static void channel_diagnostics(void) {
  uint8_t valid[32] = {0x0e, 0, 0, 14}, candidate[33];
  for (unsigned i = 0; i < 13; ++i) {
    p16(valid + 4 + 2 * i, (uint16_t)(2412 + 5 * i));
  }
  p16(valid + 30, 2484);
  RadioTransport d = {0};
  d.result.wmi_ready = true;
  d.result.stage = RADIO_CHANNEL_QUERY;
  assert(radio_decode_wmi(&d, valid, sizeof(valid)) == RADIO_OK);
  assert(d.result.channels_ready && d.result.channel_count == 14 &&
         d.result.channels[13] == 2484);
  assert(d.result.channel.check == RADIO_CHANNEL_CHECK_NONE &&
         d.result.channel.header_valid && d.result.channel.count == 14 &&
         d.result.channel.payload_bytes == 30 &&
         d.result.channel.expected_bytes == 30 &&
         !d.result.channel.entry_valid);
  assert(radio_decode_wmi(&d, valid, sizeof(valid)) == RADIO_CHANNEL_LIST &&
         d.result.channel.check == RADIO_CHANNEL_CHECK_STATE &&
         d.result.channel_count == 14);
  for (unsigned variant = 0; variant < 3; ++variant) {
    memset(&d, 0, sizeof(d));
    d.result.wmi_ready = variant != 0;
    d.result.stage = variant == 1 ? RADIO_WMI_READY : RADIO_CHANNEL_QUERY;
    d.result.channels_ready = variant == 2;
    assert(radio_decode_wmi(&d, valid, sizeof(valid)) == RADIO_CHANNEL_LIST &&
           d.result.channel.check == RADIO_CHANNEL_CHECK_STATE &&
           !d.result.channel.entry_valid);
  }
  const uint8_t counts[] = {0, 33, 255};
  for (unsigned i = 0; i < sizeof(counts); ++i) {
    memset(&d, 0, sizeof(d));
    d.result.wmi_ready = true;
    d.result.stage = RADIO_CHANNEL_QUERY;
    memcpy(candidate, valid, sizeof(valid));
    candidate[2] = 14;
    candidate[3] = counts[i];
    assert(radio_decode_wmi(&d, candidate, sizeof(valid)) ==
               RADIO_CHANNEL_LIST &&
           d.result.channel.check == RADIO_CHANNEL_CHECK_COUNT &&
           d.result.channel.reserved == 14 &&
           d.result.channel.count == counts[i] &&
           d.result.channel.expected_bytes == 2u + 2u * counts[i] &&
           !d.result.channel.entry_valid);
    assert(!d.result.channels_ready && !d.result.channel_count);
  }
  for (size_t length = 2; length <= 33; ++length) {
    if (length == sizeof(valid)) {
      continue;
    }
    memset(&d, 0, sizeof(d));
    d.result.wmi_ready = true;
    d.result.stage = RADIO_CHANNEL_QUERY;
    memcpy(candidate, valid, sizeof(valid));
    candidate[32] = 0;
    assert(radio_decode_wmi(&d, candidate, length) == RADIO_CHANNEL_LIST);
    assert(d.result.channel.check == (length < 4 ? RADIO_CHANNEL_CHECK_HEADER
                                                 : RADIO_CHANNEL_CHECK_LENGTH));
    assert(d.result.channel.payload_bytes == length - 2 &&
           !d.result.channel.entry_valid &&
           d.result.channel.header_valid == (length >= 4) &&
           !d.result.channels_ready);
  }
  const uint16_t invalid[] = {0, 2413, 2480, 5180};
  for (unsigned i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
    memset(&d, 0, sizeof(d));
    d.result.wmi_ready = true;
    d.result.stage = RADIO_CHANNEL_QUERY;
    memcpy(candidate, valid, sizeof(valid));
    p16(candidate + 4 + 2 * 6, invalid[i]);
    assert(radio_decode_wmi(&d, candidate, sizeof(valid)) ==
               RADIO_CHANNEL_LIST &&
           d.result.channel.check == RADIO_CHANNEL_CHECK_FREQUENCY &&
           d.result.channel.entry_valid && d.result.channel.entry_index == 6 &&
           d.result.channel.frequency == invalid[i]);
    assert(!d.result.channels_ready && !d.result.channel_count);
    for (unsigned j = 0; j < RADIO_CHANNELS; ++j) {
      assert(!d.result.channels[j]);
    }
  }
  // A new truncated channel reply clears previously captured candidate fields.
  assert(radio_decode_wmi(&d, valid, 2) == RADIO_CHANNEL_LIST &&
         d.result.channel.check == RADIO_CHANNEL_CHECK_HEADER);
  assert(!d.result.channel.header_valid && !d.result.channel.entry_valid &&
         !d.result.channel.frequency && !d.result.channel.count &&
         !d.result.channel.reserved &&
         d.result.channel.entry_index == UINT8_MAX);
  memset(&d, 0, sizeof(d));
  d.result.wmi_ready = true;
  d.result.stage = RADIO_CHANNEL_QUERY;
  memcpy(candidate, valid, sizeof(valid));
  p16(candidate + 4 + 2 * 4, u16(valid + 4 + 2 * 2));
  assert(radio_decode_wmi(&d, candidate, sizeof(valid)) == RADIO_CHANNEL_LIST &&
         d.result.channel.check == RADIO_CHANNEL_CHECK_DUPLICATE &&
         d.result.channel.entry_index == 4 &&
         d.result.channel.frequency == 2422 && !d.result.channels_ready &&
         !d.result.channel_count);
  memset(&d, 0, sizeof(d));
  d.result.wmi_ready = true;
  d.result.stage = RADIO_CHANNEL_QUERY;
  memcpy(candidate, valid, sizeof(valid));
  candidate[2] = 0xff; /* Reserved byte remains ignored. */
  assert(radio_decode_wmi(&d, candidate, sizeof(valid)) == RADIO_OK &&
         d.result.channel.reserved == 0xff);
  RadioChannelDiagnostic saved = d.result.channel;
  const uint8_t unrelated[] = {0xff, 0xff, 'p', 'r', 'i', 'v', 'a', 't', 'e'};
  assert(radio_decode_wmi(&d, unrelated, sizeof(unrelated)) == RADIO_OK);
  assert(!memcmp(&saved,
                 &d.result.channel,
                 sizeof(saved))); /* No unrelated payload capture. */
  assert(!strcmp(radio_channel_check_name(RADIO_CHANNEL_CHECK_DUPLICATE),
                 "DUPLICATE"));
  assert(!strcmp(radio_channel_check_name((RadioChannelCheck)255), "UNKNOWN"));
}

static void channel_surplus_word(void) {
  Fake f;
  RadioTransport r;
  setup(&f);
  f.observed_channel_shape = true;
  p16(f.ready + 2, 10);
  p16(f.ready + 4, 1544);
  f.ready[6] = 22;
  assert(run(&f, &r) == RADIO_OK && f.scans == 1 && r.result.target_count == 1);
  assert(r.result.channel_count == 13 && !r.result.channels[13] &&
         r.result.channel.payload_bytes == 30 &&
         r.result.channel.expected_bytes == 28 &&
         r.result.channel.check == RADIO_CHANNEL_CHECK_NONE);
  uint8_t p[36] = {0x0e, 0, 0, 13};
  for (unsigned i = 0; i < 13; ++i) {
    p16(p + 4 + 2 * i, (uint16_t)(2412 + 5 * i));
  }
  const uint16_t extra[] = {0, 2412, 2484, 5180, 0xffff};
  for (unsigned i = 0; i < sizeof(extra) / sizeof(*extra); ++i) {
    memset(&r, 0, sizeof(r));
    r.result.wmi_ready = true;
    r.result.stage = RADIO_CHANNEL_QUERY;
    p16(p + 30, extra[i]);
    assert(radio_decode_wmi(&r, p, 32) == RADIO_OK &&
           r.result.channel_count == 13);
    assert(!r.result.channels[13] && r.result.channels[12] == 2472 &&
           !r.result.channel.entry_valid && !r.result.channel.frequency);
  }
  // Compact and one-surplus-word forms only; never ignore partial/excess words.
  for (size_t n = 28; n <= sizeof(p); ++n) {
    memset(&r, 0, sizeof(r));
    r.result.wmi_ready = true;
    r.result.stage = RADIO_CHANNEL_QUERY;
    RadioError error = radio_decode_wmi(&r, p, n);
    if (n == 30 || n == 32) {
      assert(error == RADIO_OK && r.result.channel_count == 13);
    } else {
      assert(error == RADIO_CHANNEL_LIST &&
             r.result.channel.check == RADIO_CHANNEL_CHECK_LENGTH);
      assert(!r.result.channels_ready && !r.result.channel_count);
    }
  }
  memset(&r, 0, sizeof(r));
  r.result.wmi_ready = true;
  r.result.stage = RADIO_CHANNEL_QUERY;
  p16(p + 4 + 2 * 12,
      5180); /* A bad declared entry cannot hide behind the extra word. */
  assert(radio_decode_wmi(&r, p, 32) == RADIO_CHANNEL_LIST &&
         r.result.channel.check == RADIO_CHANNEL_CHECK_FREQUENCY);
  assert(r.result.channel.entry_index == 12 && !r.result.channel_count &&
         !r.result.channels_ready);
  p16(p + 4 + 2 * 12, 2412);
  assert(radio_decode_wmi(&r, p, 32) == RADIO_CHANNEL_LIST &&
         r.result.channel.check == RADIO_CHANNEL_CHECK_DUPLICATE);
  assert(!r.result.channel_count && !r.result.channels_ready);
}

static void command_error_diagnostics(void) {
  RadioTransport d = {0};
  uint8_t error[] = {0x05, 0x10, 0x08, 0x00, 0x01, 0x7a};
  assert(radio_decode_wmi(&d, error, 5) == RADIO_WMI_COMMAND_ERROR);
  assert(d.result.wmi_command_error_valid &&
         d.result.wmi_command_error_id == 8 &&
         d.result.wmi_command_error_code == 1);
  assert(radio_decode_wmi(&d, error, 6) == RADIO_WMI_COMMAND_ERROR &&
         d.result.wmi_command_error_code == 1);
  for (size_t n = 2; n < 5; ++n) {
    assert(radio_decode_wmi(&d, error, n) == RADIO_WMI_COMMAND_ERROR);
    assert(!d.result.wmi_command_error_valid &&
           !d.result.wmi_command_error_id && !d.result.wmi_command_error_code);
  }
  const uint8_t unrelated[] = {0xff, 0xff, 8, 0, 1};
  assert(radio_decode_wmi(&d, unrelated, sizeof(unrelated)) == RADIO_OK &&
         !d.result.wmi_command_error_valid);
  error[4] =
      0xff; /* Unknown status remains an actual failure, never success. */
  assert(radio_decode_wmi(&d, error, 5) == RADIO_WMI_COMMAND_ERROR &&
         d.result.wmi_command_error_valid &&
         d.result.wmi_command_error_code == 0xff);
}

static void hashes_lz_config(void) {
  uint8_t h[32];
  char text[65];
  assert(radio_sha256("abc", 3, h));
  for (unsigned i = 0; i < 32; ++i) {
    snprintf(text + 2 * i, 3, "%02x", h[i]);
  }
  assert(!strcmp(
      text,
      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  assert(radio_sha256("", 0, h));
  for (unsigned i = 0; i < 32; ++i) {
    snprintf(text + 2 * i, 3, "%02x", h[i]);
  }
  assert(!strcmp(
      text,
      "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
  uint32_t expanded = 0;
  const uint8_t literal[] = {0x7f, 1, 2, 3};
  assert(radio_lz_size(literal, 4, 3, &expanded) && expanded == 3);
  assert(!radio_lz_size(literal, 4, 2, &expanded));
  const uint8_t copy[] = {0x7f, 1, 2, 3, 0x7f, 3, 3, 4};
  assert(radio_lz_size(copy, 8, 7, &expanded) && expanded == 7);
  const uint8_t escaped[] = {0x7f, 0x7f, 0, 1};
  assert(radio_lz_size(escaped, 4, 2, &expanded) && expanded == 2);
  const uint8_t back[] = {0x7f, 0x7f, 1, 1};
  assert(!radio_lz_size(back, 4, 100, &expanded));
  const uint8_t truncated[] = {0x7f, 1, 2, 0x7f};
  assert(!radio_lz_size(truncated, 4, 100, &expanded));
  const uint8_t overflow[] = {0x7f, 1, 0x7f, 0xff, 0xff, 0xff, 0xff, 0xff};
  assert(!radio_lz_size(overflow, 8, 100, &expanded));
  WifiConfig c;
  const char *valid =
      "schema=m2-v1\nexport_root=sd:/ftp/"
      "\nfirmware_profile=ar6014-nwm-11264\nallow_log_write=1\nscan_ssid_hex="
      "415021\n";
  assert(!wifi_parse_scan_config(valid, strlen(valid), &c) &&
         c.allow_log_write && c.ssid_length == 3 && !memcmp(c.ssid, "AP!", 3));
  const char *invalid = "schema=m2-v1\nexport_root=sd:/\n";
  assert(wifi_parse_scan_config(invalid, strlen(invalid), &c) &&
         !c.allow_log_write && !c.ssid_length);
  assert(wifi_parse_scan_config(NULL, 0, &c));
}

static void decoder_tests(void) {
  RadioTransport d = {0};
  uint8_t p[64] = {1, 2, 10, 0, 8, 0, 0, 0, 1, 6, 1, 1, 1, 1, 1, 1};
  d.result.credit_total = 4;
  d.result.credit_available = 1;
  d.result.endpoints[1] = (RadioEndpoint){0x100, 1536, 3};
  uint8_t ep;
  const uint8_t *body;
  size_t n;
  assert(radio_decode_htc(&d, p, 16, &ep, &body, &n) == RADIO_OK && n == 2 &&
         d.result.credit_available == 4);
  assert(radio_decode_htc(&d, p, 16, &ep, &body, &n) == RADIO_HTC_CREDITS &&
         d.result.credit_available == 4);
  p[0] = 8;
  assert(radio_decode_htc(&d, p, 16, &ep, &body, &n) == RADIO_HTC_FORMAT);
  p[0] = 1;
  p[4] = 12;
  assert(radio_decode_htc(&d, p, 16, &ep, &body, &n) == RADIO_HTC_FORMAT);
  p[4] = 8;
  p[9] = 5;
  assert(radio_decode_htc(&d, p, 16, &ep, &body, &n) == RADIO_HTC_CREDITS);
  uint8_t ready[18] = {1, 0x10, 2};
  for (size_t i = 0; i < 18; ++i) {
    assert(radio_decode_wmi(&d, ready, i) != RADIO_OK);
  }
  assert(radio_decode_wmi(&d, ready, 18) == RADIO_OK);
  assert(radio_decode_wmi(&d, ready, 18) ==
         RADIO_WMI_FORMAT); /* Duplicate READY. */
  uint8_t complete[6] = {0x0a, 0x10};
  d.result.stage = RADIO_SCAN;
  assert(radio_decode_wmi(&d, complete, 6) == RADIO_OK);
  assert(radio_decode_wmi(&d, complete, 6) == RADIO_WMI_FORMAT);
  memset(&d, 0, sizeof(d));
  WifiConfig cfg = {.ssid_length = 3, .ssid = {'A', 'P', '!'}};
  d.config = &cfg;
  d.result.wmi_ready = true;
  d.result.stage = RADIO_SCAN;
  d.result.channel_count = 1;
  d.result.channels[0] = 2412;
  uint8_t event[35] = {0};
  p16(event, 0x1004);
  p16(event + 2, 2412);
  event[4] = 1;
  event[8] = 2;
  event[30] = 0;
  event[31] = 3;
  memcpy(event + 32, "AP!", 3);
  assert(radio_decode_wmi(&d, event, sizeof(event)) == RADIO_OK &&
         d.result.target_count == 1);
  assert(radio_decode_wmi(&d, event, sizeof(event)) == RADIO_OK &&
         d.result.ap_count == 1 && d.result.target_count == 1);
  event[31] = 4;
  assert(radio_decode_wmi(&d, event, sizeof(event)) == RADIO_OK &&
         d.event_ignored && d.result.rejected_bss == 1 &&
         d.result.ap_count == 1);
  event[31] = 3;
  p16(event + 2, 2484);
  assert(radio_decode_wmi(&d, event, sizeof(event)) == RADIO_CHANNEL_LIST &&
         !d.event_ignored && d.result.rejected_bss == 1);
  p16(event + 2, 2412);
  for (unsigned malformed = 0; malformed < 8; ++malformed) {
    uint8_t beacon[80] = {0};
    memcpy(beacon, event, sizeof(event));
    size_t length = sizeof(event);
    switch (malformed) {
      case 0:  // Incomplete final IE header.
        beacon[length++] = 221;
        break;
      case 1:  // Duplicate SSID, even if the second instance is empty.
        length += 2;
        break;
      case 2:  // No SSID.
        beacon[30] = 1;
        break;
      case 3:  // Oversized SSID with a complete payload.
        beacon[31] = 33;
        length = 32 + 33;
        break;
      case 4:  // Unsupported RSN version.
        beacon[length++] = 48;
        beacon[length++] = 2;
        beacon[length++] = 2;
        beacon[length++] = 0;
        break;
      case 5:  // Duplicate RSN.
        for (unsigned duplicate = 0; duplicate < 2; ++duplicate) {
          beacon[length++] = 48;
          beacon[length++] = 2;
          beacon[length++] = 1;
          beacon[length++] = 0;
        }
        break;
      case 6:  // Truncated beacon fixed fields, intact firmware header.
        length = 29;
        break;
      case 7:
        beacon[8] = 1;  // Invalid multicast BSSID.
        break;
    }
    uint32_t rejected = d.result.rejected_bss;
    uint16_t accepted = d.result.bss_events;
    assert(radio_decode_wmi(&d, beacon, length) == RADIO_OK &&
           d.event_ignored && d.result.rejected_bss == rejected + 1 &&
           d.result.bss_events == accepted && d.result.ap_count == 1 &&
           d.result.target_count == 1);
  }
  event[32] = 'x';
  for (unsigned i = 1; i < 32; ++i) {
    event[13] = (uint8_t)i;
    assert(radio_decode_wmi(&d, event, sizeof(event)) == RADIO_OK);
  }
  assert(d.result.ap_count == 32 && d.result.target_count == 1);
  event[13] = 32;
  assert(radio_decode_wmi(&d, event, sizeof(event)) == RADIO_OK &&
         d.result.ap_overflow == 1);
  event[32] = 'A';
  assert(radio_decode_wmi(&d, event, sizeof(event)) == RADIO_OK &&
         d.result.target_count == 2);
  assert(d.result.ap_count ==
         32); /* Matching AP replaces an unmatched overflow entry. */
  d.result.bss_events = d.result.ap_overflow = UINT16_MAX;
  d.result.rejected_bss = UINT32_MAX;
  event[13] = 33;
  event[32] = 'x';
  assert(radio_decode_wmi(&d, event, sizeof(event)) == RADIO_OK &&
         !d.event_ignored && d.result.bss_events == UINT16_MAX &&
         d.result.ap_overflow == UINT16_MAX);
  event[31] = 255;
  assert(radio_decode_wmi(&d, event, sizeof(event)) == RADIO_OK &&
         d.event_ignored && d.result.rejected_bss == UINT32_MAX);
  // Invalid framing and events outside a scan remain protocol errors.
  assert(radio_decode_wmi(&d, event, 1) == RADIO_WMI_FORMAT);
  assert(radio_decode_wmi(&d, event, 17) == RADIO_WMI_FORMAT);
  d.result.scan_done = true;
  assert(radio_decode_wmi(&d, event, sizeof(event)) == RADIO_WMI_FORMAT);
}

static void fuzz(void) {
  uint32_t rng = 1;
  uint8_t p[RADIO_PACKET_MAX];
  for (unsigned turn = 0; turn < 20000; ++turn) {
    for (unsigned i = 0; i < sizeof(p); ++i) {
      rng = rng * 1664525u + 1013904223u;
      p[i] = (uint8_t)(rng >> 24);
    }
    size_t n = rng % sizeof(p);
    RadioTransport d = {0};
    WifiConfig cfg = {0};
    d.config = &cfg;
    d.result.wmi_ready = true;
    d.result.stage = RADIO_SCAN;
    uint8_t ep;
    const uint8_t *body;
    size_t size;
    uint32_t expanded;
    (void)radio_decode_htc(&d, p, n, &ep, &body, &size);
    (void)radio_decode_wmi(&d, p, n);
    (void)radio_lz_size(p, n, 0x20000, &expanded);
    (void)wifi_parse_scan_config((const char *)p, n, &cfg);
    // Keep outer framing valid to fuzz deeper trailer/IE length arithmetic.
    if (n >= 6) {
      p[0] = 1;
      p[1] = 2;
      p16(p + 2, (uint16_t)(n - 6));
      d.result.endpoints[1].service = 0x100;
      (void)radio_decode_htc(&d, p, n, &ep, &body, &size);
    }
    if (n >= 30) {
      d.result.channel_count = 1;
      d.result.channels[0] = 2412;
      p16(p, 0x1004);
      p16(p + 2, 2412);
      p[4] = 1;
      p[8] = 2;
      (void)radio_decode_wmi(&d, p, n);
    }
    if (n >= 2) {
      memset(&d, 0, sizeof(d));
      d.result.wmi_ready = true;
      d.result.stage = RADIO_CHANNEL_QUERY;
      p16(p, 0x000e);
      (void)radio_decode_wmi(&d, p, n);
      p16(p, 0x1005);
      (void)radio_decode_wmi(&d, p, n);
    }
  }
}

typedef struct {
  const RadioScanPlan *plan;
  unsigned seen;
  unsigned completions;
} HiddenObserved;

static void observe_hidden(void *ctx, const uint8_t *packet, size_t size) {
  HiddenObserved *observed = ctx;
  if (size >= 2 && u16(packet) == 0x100a) {
    ++observed->completions;
  }
  if (size < 32 || u16(packet) != 0x1004 || packet[4] != 2) {
    return;
  }
  for (unsigned i = 0; i < observed->plan->count; ++i) {
    const WifiConfig *profile = observed->plan->networks[i];
    if (packet[31] == profile->ssid_length &&
        size >= 32u + profile->ssid_length &&
        !memcmp(packet + 32, profile->ssid, profile->ssid_length)) {
      observed->seen |= 1u << i;
    }
  }
}

static void directed_scan_tests(void) {
  Fake fake;
  RadioTransport transport;
  setup(&fake);
  fake.hidden = true;
  fake.hidden_count = 6;
  fake.return_credit = true;
  fake.stale_scan_events = true;
  RadioScanPlan plan = {.count = 6};
  for (unsigned i = 0; i < 6; ++i) {
    // Full-length binary SSIDs, including NUL: compare exact length/bytes.
    fake.hidden_profiles[i].ssid_length = 32;
    fake.hidden_profiles[i].ssid[0] = (uint8_t)i;
    fake.hidden_profiles[i].ssid[31] = (uint8_t)(0x80 + i);
    plan.networks[i] = &fake.hidden_profiles[i];
  }
  fake.config = fake.hidden_profiles[0];
  SdioLink link = {&fake,
                   transfer,
                   direct,
                   clock_ticks,
                   cancelled,
                   1,
                   begin_service,
                   NULL,
                   NULL};
  HiddenObserved observed = {.plan = &plan};
  assert(radio_run_observed(&transport,
                            &link,
                            &fake.identity,
                            &fake.profile,
                            &fake.firmware,
                            &fake.config,
                            NULL,
                            observe_hidden,
                            &observed,
                            &plan) == RADIO_OK);
  assert(fake.scans == 2 && fake.scan_slots[0] == 5 && fake.scan_slots[1] == 1);
  assert(observed.seen == 63 && observed.completions == 2);
  assert(transport.result.ap_count == 6 && transport.result.target_count == 1);
  for (unsigned i = 0; i < 6; ++i) {
    assert(!fake.probe_slots[i].ssid_length);
  }
  assert(!transport.recovering && radio_begin_service(&transport, 0));
  // Configuration change: duplicate SSIDs consume one probe slot, and stale
  // batch/completion data cannot supply names to the new observer.
  plan.count = 2;
  plan.networks[0] = plan.networks[1] = &fake.hidden_profiles[5];
  fake.config = fake.hidden_profiles[5];
  observed.seen = observed.completions = 0;
  assert(radio_rescan(
             &transport, &fake.config, observe_hidden, &observed, &plan) ==
         RADIO_OK);
  assert(fake.scans == 3 && fake.scan_slots[2] == 1);
  assert(observed.seen == 3 && observed.completions == 1);
  for (unsigned i = 0; i < 6; ++i) {
    assert(!fake.probe_slots[i].ssid_length);
  }
  // Empty plans are truly passive. Hidden beacons cannot inherit a previously
  // probed name, and malformed directed responses cannot select the target.
  fake.stale_scan_events = false;
  observed.seen = observed.completions = 0;
  assert(
      radio_rescan(&transport, &fake.config, observe_hidden, &observed, NULL) ==
      RADIO_AP_NOT_FOUND);
  assert(!fake.active_scan && !observed.seen);
  fake.malformed_hidden = true;
  assert(radio_rescan(
             &transport, &fake.config, observe_hidden, &observed, &plan) ==
         RADIO_AP_NOT_FOUND);
  assert(!observed.seen && transport.result.rejected_bss == 1);
  // Missing completion of batch two must fail the whole discovery cycle even
  // if batch one already supplied a usable candidate.
  for (unsigned failure = 0; failure < 3; ++failure) {
    setup(&fake);
    fake.hidden = true;
    fake.hidden_count = 6;
    fake.return_credit = true;
    plan.count = 6;
    for (unsigned i = 0; i < 6; ++i) {
      fake.hidden_profiles[i] = fake.config;
      fake.hidden_profiles[i].ssid[2] += (uint8_t)i;
      plan.networks[i] = &fake.hidden_profiles[i];
    }
    fake.stall_scan_number = failure == 0 ? 2 : 0;
    fake.fail_probe_write = failure == 1 ? 3 : failure == 2 ? 13 : 0;
    observed = (HiddenObserved){.plan = &plan};
    RadioError error = radio_run_observed(&transport,
                                          &link,
                                          &fake.identity,
                                          &fake.profile,
                                          &fake.firmware,
                                          &fake.config,
                                          NULL,
                                          observe_hidden,
                                          &observed,
                                          &plan);
    assert(error == (failure == 0 ? RADIO_SCAN_TIMEOUT : RADIO_CANCELLED));
    assert(!radio_begin_service(&transport, 0));
    assert(failure ? true : (observed.seen == 31 && observed.completions == 1));
  }
  setup(&fake);
  plan.count = 7;
  assert(radio_run_observed(&transport,
                            &link,
                            &fake.identity,
                            &fake.profile,
                            &fake.firmware,
                            &fake.config,
                            NULL,
                            NULL,
                            NULL,
                            &plan) == RADIO_ARGUMENT &&
         !fake.io_calls);
  plan.count = 1;
  plan.networks[0] = NULL;
  assert(radio_run_observed(&transport,
                            &link,
                            &fake.identity,
                            &fake.profile,
                            &fake.firmware,
                            &fake.config,
                            NULL,
                            NULL,
                            NULL,
                            &plan) == RADIO_ARGUMENT &&
         !fake.io_calls);
  fake.config.ssid_length = 0;
  plan.networks[0] = &fake.config;
  assert(radio_run_observed(&transport,
                            &link,
                            &fake.identity,
                            &fake.profile,
                            &fake.firmware,
                            &fake.config,
                            NULL,
                            NULL,
                            NULL,
                            &plan) == RADIO_ARGUMENT &&
         !fake.io_calls);
}

// Exercise production transport state through actual mailbox/event handling,
// with the same live owner across rescans. Both trace-enabled/disabled builds
// run this; diagnostic bookkeeping must never control protocol behavior.
static void stream_lifetime_tests(void) {
  Fake fake;
  RadioTransport transport;
  setup(&fake);
  fake.return_credit = true;
  SdioLink link = {&fake,
                   transfer,
                   direct,
                   clock_ticks,
                   cancelled,
                   1,
                   begin_service,
                   NULL,
                   NULL};
  assert(radio_run(&transport,
                   &link,
                   &fake.identity,
                   &fake.profile,
                   &fake.firmware,
                   &fake.config,
                   NULL) == RADIO_OK);
  assert(radio_begin_service(&transport, 0));
  const uint8_t stream[63] = {[8] = 0x88, [9] = 0x13, [61] = 0xff};
  assert(!transport.best_effort_stream);
  fake.io_error = true;
  assert(radio_control_try(&transport, 5, stream, sizeof(stream)) == RADIO_IO);
  assert(!transport.best_effort_stream && !fake.stream_creates);
  fake.io_error = false;
  assert(radio_control_try(&transport, 5, stream, sizeof(stream)) == RADIO_OK);
  assert(transport.best_effort_stream && fake.stream_creates == 1);
  unsigned writes = fake.writes;
  assert(radio_control_try(&transport, 5, stream, sizeof(stream)) == RADIO_OK);
  assert(fake.writes == writes);  // No duplicate CREATE, even across reconnect.
  assert(radio_rescan(&transport, &fake.config, NULL, NULL, NULL) == RADIO_OK);
  assert(transport.best_effort_stream && fake.stream_creates == 1);
  assert(radio_control_try(&transport, 5, stream, sizeof(stream)) == RADIO_OK);
  assert(fake.stream_creates == 1);

  uint8_t endpoint;
  const uint8_t *packet;
  size_t bytes;
  // Drain queued credit reports before injecting each notification.
  while (radio_receive(&transport, 1, &endpoint, &packet, &bytes) == RADIO_OK) {
  }
  uint8_t timeout[7] = {7, 0x10, 0, 0, 0, 0, 0};
  for (unsigned variant = 0; variant < 5; ++variant) {
    timeout[5] = variant == 2 ? 4 : variant == 3 ? 1 : 0;
    size_t length = variant == 0 ? 2 : variant == 1 ? 7 : 6;
    queue(&fake, fake.control_endpoint, timeout, length);
    assert(radio_receive(&transport, 1, &endpoint, &packet, &bytes) ==
           RADIO_OK);
    assert(transport.best_effort_stream == (variant != 4));
  }

  // A SYNC barrier does not manufacture a stream after timeout.
  writes = fake.stream_creates;
  assert(radio_data_try(&transport, 2, (uint8_t[]){0, 2}, 2) == RADIO_OK);
  assert(!transport.best_effort_stream && fake.stream_creates == writes);
  uint8_t data[145];
  for (unsigned i = 0; i < sizeof(data); ++i) {
    data[i] = (uint8_t)i;
  }
  uint16_t saved_credits = transport.result.credit_available;
  transport.result.credit_available = 2;  // Data needs two, CREATE needs one.
  writes = fake.writes;
  assert(radio_data_try(&transport, 2, data, sizeof(data)) ==
         RADIO_HTC_CREDITS);
  assert(fake.writes == writes && !transport.best_effort_stream);
  transport.result.credit_available = saved_credits;
  assert(radio_data_try(&transport, 2, data, sizeof(data)) == RADIO_OK);
  assert(transport.best_effort_stream && fake.stream_creates == 2);
  assert(radio_data_try(&transport, 2, data, sizeof(data)) == RADIO_OK);
  assert(fake.stream_creates == 2);

  // An expiry received inside rescan must also clear the retained state.
  queue(&fake, fake.control_endpoint, timeout, 6);
  assert(radio_rescan(&transport, &fake.config, NULL, NULL, NULL) == RADIO_OK);
  assert(!transport.best_effort_stream);
  fake.fail_data = true;
  assert(radio_data_try(&transport, 2, data, sizeof(data)) == RADIO_IO);
  assert(transport.best_effort_stream && fake.stream_creates == 3);
  // CREATE succeeded even though payload submission failed; retain its state.
  fake.fail_data = false;
  assert(radio_data_try(&transport, 2, data, sizeof(data)) == RADIO_OK);
  assert(fake.stream_creates == 3);

  setup(&fake);
  assert(radio_run(&transport,
                   &link,
                   &fake.identity,
                   &fake.profile,
                   &fake.firmware,
                   &fake.config,
                   NULL) == RADIO_OK);
  assert(!transport.best_effort_stream);  // Full bootstrap invalidates state.
  puts(
      "Radio stream lifetime: reconnect, expiry, credits and failed writes "
      "passed");
}

#if FIRMFTP_RADIO_TRACE
static SdioError fail_second_chunk(
    void *ctx, bool write, uint32_t address, uint8_t *data, size_t bytes) {
  unsigned *calls = ctx;
  (void)data;
  assert(write && bytes == 512 && address == 0xb80u + *calls * 512u);
  return ++*calls == 2 ? SDIO_DATA_TIMEOUT : SDIO_OK;
}

static uint32_t trace_ticks(void *ctx) {
  return *(unsigned *)ctx;
}

static bool trace_cancel(void *ctx) {
  (void)ctx;
  return false;
}

static void trace_tests(void) {
  Fake fake;
  RadioTransport transport;
  setup(&fake);
  SdioLink link = {&fake,
                   transfer,
                   direct,
                   clock_ticks,
                   cancelled,
                   1,
                   begin_service,
                   NULL,
                   NULL};
  assert(radio_run(&transport,
                   &link,
                   &fake.identity,
                   &fake.profile,
                   &fake.firmware,
                   &fake.config,
                   NULL) == RADIO_OK);
  assert(radio_begin_service(&transport, 0));
  const uint8_t timeout[] = {7, 16, 0, 0, 0, 0};
  fake.head = fake.tail = 0;
  queue(&fake, fake.control_endpoint, timeout, sizeof(timeout));
  uint8_t endpoint;
  const uint8_t *packet;
  size_t bytes;
  transport.trace.observed_streams = 1;
  assert(radio_receive(&transport, 1, &endpoint, &packet, &bytes) == RADIO_OK);
  assert(transport.trace.stream_timeouts == 1 &&
         transport.trace.observed_streams == 0);
  assert(radio_trace_at(&transport.trace, transport.trace.count - 1)->id ==
         0x1007);
  radio_trace_event(&transport, timeout, 2);
  assert(transport.trace.malformed_timeouts == 1 && !transport.trace.frozen);

  // An already-faulted target is deliberately still checked only at the
  // existing uncached status read. Instrumentation must not change I/O order.
  fake.head = fake.tail = 0;
  queue(&fake, fake.control_endpoint, timeout, sizeof(timeout));
  transport.lookahead = u32(fake.queue[0]);
  fake.target_fault = true;
  fake.status_reads = 0;
  assert(radio_receive(&transport, 1, &endpoint, &packet, &bytes) == RADIO_OK);
  assert(fake.status_reads == 0 && transport.trace.rx_cached);
  queue(&fake, fake.control_endpoint, timeout, sizeof(timeout));
  uint32_t pending = u32(fake.queue[fake.head]);
  assert(radio_receive(&transport, 1, &endpoint, &packet, &bytes) ==
         RADIO_TARGET_ERROR);
  assert(fake.status_reads == 1 && transport.trace.frozen &&
         transport.trace.status_valid && transport.trace.lookahead_valid == 1 &&
         transport.trace.status_lookahead == pending);
  RadioTrace frozen = transport.trace;
  radio_trace_clock(&transport, 999999);
  radio_trace_record(&transport, RADIO_TRACE_RESCAN_BEGIN, 0, 0, 0, 0, 0);
  radio_trace_event(&transport, timeout, sizeof(timeout));
  radio_trace_status(&transport, (const uint8_t[16]){0});
  assert(!memcmp(&frozen, &transport.trace, sizeof(frozen)));

  // Timer wrapping, ring eviction and a preserved reconnect boundary.
  memset(&transport, 0, sizeof(transport));
  const SdioLink clock = {.ticks_per_ms = 1};
  transport.link = &clock;
  radio_trace_clock(&transport, UINT32_MAX - 5);
  radio_trace_clock(&transport, 3);
  radio_trace_record(&transport, RADIO_TRACE_RESCAN_BEGIN, 0, 0, 0, 0, 1);
  assert(transport.trace.before_rescan.ms == 9 &&
         transport.trace.before_rescan.generation == 1);
  for (unsigned i = 0; i < RADIO_TRACE_CAPACITY + 10; ++i) {
    radio_trace_record(&transport, RADIO_TRACE_PHASE, i, 0, 0, 0, 0);
  }
  assert(transport.trace.count == RADIO_TRACE_CAPACITY &&
         transport.trace.overwritten == 11 &&
         radio_trace_at(&transport.trace, 0)->sequence == 12 &&
         radio_trace_at(&transport.trace, RADIO_TRACE_CAPACITY) == NULL &&
         transport.trace.before_rescan.sequence == 1);

  // The recorder copies only allowlisted command fields, never a key or a
  // configured network name. Failed submission must not claim stream creation.
  transport.result.wmi_ready = true;
  transport.result.control_endpoint = 1;
  uint8_t key[53];
  memset(key, 0xab, sizeof(key));
  p16(key, 0x16);
  key[2] = 2;
  key[3] = 4;
  key[4] = 1;
  radio_trace_tx(&transport, false, 1, key, sizeof(key), 0);
  radio_trace_tx(&transport, true, 1, key, sizeof(key), 0);
  const RadioTraceRecord *last =
      radio_trace_at(&transport.trace, RADIO_TRACE_CAPACITY - 1);
  assert(last->id == 0x16 && last->value == 0x010402 && last->bytes == 51 &&
         transport.trace.last_tx_end == last->sequence);
  for (size_t i = 0; i + 8 <= sizeof(transport.trace); ++i) {
    assert(memcmp((const uint8_t *)&transport.trace + i, key + 10, 8));
  }
  uint8_t stream[65] = {5};
  stream[63] = 0xff;
  radio_trace_tx(&transport, true, 1, stream, sizeof(stream), RADIO_CANCELLED);
  assert(!transport.trace.observed_streams);
  radio_trace_tx(&transport, true, 1, stream, sizeof(stream), RADIO_OK);
  assert(transport.trace.observed_streams == 1);
  radio_trace_event(&transport, timeout, sizeof(timeout));
  assert(!transport.trace.observed_streams);
  uint8_t eapol[40] = {0};
  memcpy(eapol + 16, (const uint8_t[]){0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e}, 8);
  eapol[25] = 3;
  eapol[30] = 0x8a;
  radio_trace_data_rx(&transport, 2, eapol, sizeof(eapol));
  last = radio_trace_at(&transport.trace, transport.trace.count - 1);
  assert(last->kind == RADIO_TRACE_DATA_RX && last->id == 2 &&
         last->value == 0x8a03);

  // A snapshot respects sink filtering and does not mutate capture state.
  char history[8192];
  EventLog log;
  event_log_init(&log, 0, history, sizeof(history));
  event_log_level(&log, LOG_INFO);
  uint64_t before = log.next;
  radio_trace_log(&transport, &log);
  assert(log.next == before);
  event_log_level(&log, LOG_DEBUG);
  frozen = transport.trace;
  radio_trace_log(&transport, &log);
  assert(log.next > before &&
         !memcmp(&frozen, &transport.trace, sizeof(frozen)));

  // A complete expanded recorder must reach the file FIFO without depending
  // on SD progress. Diagnostics remain best effort, not blocking backpressure.
  LogFile *file_log = malloc(sizeof(*file_log));
  assert(file_log);
  event_log_init(&log, 0, history, sizeof(history));
  event_log_levels(&log, LOG_INFO, LOG_DEBUG);
  const LogIo no_io = {0};
  log_file_init(file_log, &log, &no_io, true, 0);
  assert(event_log_diagnostics_begin(&log, false));
  radio_trace_log(&transport, &log);
  assert(!log.diagnostic_file_dropped && !file_log->failed &&
         !file_log->pending && file_log->cursor == 0 &&
         file_log->queued > 1024 * 1024 && file_log->queued < LOG_QUEUE);
  file_log->queue[file_log->queued] = 0;
  unsigned exported = 0;
  const char *position = file_log->queue;
  while ((position = strstr(position, "radio trace: record #"))) {
    ++exported;
    ++position;
  }
  assert(exported == RADIO_TRACE_CAPACITY);
  char expected[64];
  snprintf(expected,
           sizeof(expected),
           "record #%lu ",
           (unsigned long)radio_trace_at(&transport.trace, 0)->sequence);
  assert(strstr(file_log->queue, expected));
  snprintf(
      expected,
      sizeof(expected),
      "record #%lu ",
      (unsigned long)radio_trace_at(&transport.trace, RADIO_TRACE_CAPACITY - 1)
          ->sequence);
  assert(strstr(file_log->queue, expected));
  event_log_diagnostics_end(&log);
  log.file = NULL;
  free(file_log);

  // Partial mailbox failure records the completed prefix before cleanup; no
  // successful transfer or spent credit is manufactured from that prefix.
  memset(&transport, 0, sizeof(transport));
  unsigned calls = 0;
  const SdioLink partial = {.ctx = &calls,
                            .transfer = fail_second_chunk,
                            .ticks = trace_ticks,
                            .cancel = trace_cancel,
                            .ticks_per_ms = 1};
  transport.link = &partial;
  transport.service_active = true;
  transport.result.wmi_ready = true;
  transport.result.credit_size = 1544;
  transport.result.credit_total = transport.result.credit_available = 10;
  transport.result.endpoints[2] = (RadioEndpoint){0x101, 1536, 0};
  transport.best_effort_stream = true;  // Isolate partial mailbox failure.
  uint8_t data[1100] = {0};
  assert(radio_data_try(&transport, 2, data, sizeof(data)) == RADIO_IO);
  assert(calls == 2 && transport.trace.frozen &&
         transport.trace.mailbox_bytes == 1106 &&
         transport.trace.mailbox_padded == 1152 &&
         transport.trace.mailbox_completed == 512 &&
         transport.result.credit_available == 10 &&
         !transport.result.tx_packets);
  last = radio_trace_at(&transport.trace, transport.trace.count - 1);
  assert(last->kind == RADIO_TRACE_IO_FAILURE && last->value == 0xd80 &&
         last->result == SDIO_DATA_TIMEOUT);
  puts(
      "Radio trace: cached fault/status, timeout metadata, ring/freeze, "
      "timer wrap, privacy and filtered output passed");
}
#endif

typedef struct {
  uint8_t packet[RADIO_PACKET_MAX];
  size_t padded, completed;
  unsigned calls, fail_at;
  SdioError failure;
} MailboxFake;
static uint32_t mailbox_clock(void *ctx) {
  (void)ctx;
  return 0;
}
static bool mailbox_cancel(void *ctx) {
  (void)ctx;
  return false;
}
static SdioError mailbox_transfer(
    void *ctx, bool write, uint32_t address, uint8_t *data, size_t bytes) {
  MailboxFake *fake = ctx;
  if (address == 0x400) {
    assert(!write && bytes == 16);
    memset(data, 0, bytes);
    data[0] = data[5] = 1;
    memcpy(data + 8, fake->packet, 4);
    return SDIO_OK;
  }
  size_t remaining = fake->padded - fake->completed;
  assert(bytes == (remaining > 512 ? 512 : remaining));
  assert(address == 0x1000 - fake->padded + fake->completed);
  if (++fake->calls == fake->fail_at) {
    return fake->failure;
  }
  if (write) {
    memcpy(fake->packet + fake->completed, data, bytes);
  } else {
    memcpy(data, fake->packet + fake->completed, bytes);
  }
  fake->completed += bytes;
  return SDIO_OK;
}
static void mailbox_boundaries(void) {
  const size_t sizes[] = {24, 121, 122, 123, 505, 506, 507, 1018, 1524, 1536};
  uint8_t payload[1536];
  for (size_t i = 0; i < sizeof(payload); ++i) {
    payload[i] = (uint8_t)(i * 13);
  }
  for (unsigned size = 0; size < sizeof(sizes) / sizeof(sizes[0]); ++size) {
    size_t bytes = sizes[size], padded = (bytes + 6 + 127) & ~(size_t)127;
    unsigned chunks = (padded + 511) / 512;
    for (unsigned write = 0; write < 2; ++write) {
      // Success plus cancellation and IO failure at each chunk boundary.
      for (unsigned fault = 0; fault <= chunks * 2; ++fault) {
        MailboxFake fake = {
            .padded = padded,
            .fail_at = (fault + 1) / 2,
            .failure = fault % 2 ? SDIO_CANCELLED : SDIO_DATA_TIMEOUT};
        SdioLink link = {.ctx = &fake,
                         .transfer = mailbox_transfer,
                         .ticks = mailbox_clock,
                         .cancel = mailbox_cancel,
                         .ticks_per_ms = 1};
        RadioTransport transport = {0};
        transport.link = &link;
        transport.service_active = transport.best_effort_stream = true;
        transport.result.wmi_ready = true;
        transport.result.control_endpoint = 1;
        transport.result.credit_size = 128;
        transport.result.credit_total = transport.result.credit_available = 32;
        transport.result.endpoints[2].service = 0x101;
        transport.result.endpoints[2].max_message = sizeof(payload);
        if (!write) {
          fake.packet[0] = 2;
          p16(fake.packet + 2, bytes);
          memcpy(fake.packet + 6, payload, bytes);
        }
        uint8_t endpoint = 0;
        const uint8_t *received = NULL;
        size_t received_bytes = 0;
        RadioError error =
            write ? radio_data_try(&transport, 2, payload, bytes)
                  : radio_receive(
                        &transport, 1, &endpoint, &received, &received_bytes);
        RadioError expected = !fault      ? RADIO_OK
                              : fault % 2 ? RADIO_CANCELLED
                                          : RADIO_IO;
        assert(error == expected);
        if (!fault) {
          assert(fake.completed == padded && fake.calls == chunks);
          assert(transport.result.tx_packets == write &&
                 transport.result.rx_packets == !write);
          if (write) {
            assert(!memcmp(fake.packet + 6, payload, bytes));
            for (size_t i = bytes + 6; i < padded; ++i) {
              assert(!fake.packet[i]);
            }
            assert(transport.result.credit_available == 32 - padded / 128);
          } else {
            assert(endpoint == 2 && received_bytes == bytes &&
                   !memcmp(received, payload, bytes));
          }
        } else {
          assert(fake.calls == fake.fail_at &&
                 fake.completed == (fake.fail_at - 1) * 512);
          assert(!transport.result.tx_packets && !transport.result.rx_packets);
          assert(transport.result.credit_available == 32 &&
                 !transport.result.endpoints[2].debt);
        }
      }
    }
  }
}

static void bootstrap_boundaries(void) {
  Fake fake;
  RadioTransport transport;
  for (unsigned failure = 1; failure <= 4; ++failure) {
    for (unsigned cancel = 0; cancel < 2; ++cancel) {
      setup(&fake);
      fake.direct_fail = failure;
      fake.direct_error = cancel ? SDIO_CANCELLED : SDIO_CONTROLLER_ERROR;
      assert(run(&fake, &transport) == (cancel ? RADIO_CANCELLED : RADIO_IO));
      assert(fake.direct_calls == failure && !transport.result.htc_ready);
    }
  }
  setup(&fake);
  // Full profile-sized synthetic blobs, with odd tails where the native
  // firmware has them. No private firmware bytes are used by this test.
  uint32_t total = 0;
  const RadioProfile *profile = radio_profile();
  for (unsigned i = 0; i < 4; ++i) {
    size_t bytes = profile->blobs[i].size;
    uint8_t *blob = malloc(bytes);
    assert(blob);
    for (size_t at = 0; at < bytes; ++at) {
      blob[at] = (uint8_t)(at * 7 + i);
    }
    fake.firmware.data[i] = blob;
    fake.firmware.size[i] = fake.profile.blobs[i].size = bytes;
    assert(radio_sha256(blob, bytes, fake.profile.blobs[i].sha256));
    total += bytes;
  }
  fake.verify_uploads = true;
  assert(run(&fake, &transport) == RADIO_OK);
  assert(fake.blob_step == 5 && !fake.blob_offset);
  assert(transport.result.upload_bytes == total + fake.firmware.size[3]);
  for (unsigned i = 0; i < 4; ++i) {
    free((void *)fake.firmware.data[i]);
  }
}

int main(void) {
  bootstrap_boundaries();
  mailbox_boundaries();
#if FIRMFTP_RADIO_TRACE
  trace_tests();
#else
  unsigned side_effect = 0;
  radio_trace_record(++side_effect);
  assert(!side_effect);  // Disabled diagnostics do not evaluate arguments.
#endif
  hashes_lz_config();
  firmware_versions();
  integration();
  observed_session();
  malformed_scan_observations();
  service_tests();
  stream_lifetime_tests();
  rescan_tests();
  directed_scan_tests();
  persistent_scan_tests();
  htc_diagnostics();
  endpoint_capacity();
  channel_diagnostics();
  channel_surplus_word();
  command_error_diagnostics();
  decoder_tests();
  fuzz();
  puts(
      "Radio host: bootstrap/scan fake transport, parser/deadline/error tests "
      "and 20000 fuzz inputs passed");
  return 0;
}
