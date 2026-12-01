/* SPDX-License-Identifier: GPL-3.0-only */
#include "wifi_credentials.h"
#include "wifi_auth.h"
#include "firmftp_config.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
  unsigned calls;
  unsigned used;
  unsigned fail;
  uint32_t clock;
  uint32_t step;
  bool cancel;
  bool after;
  unsigned polls;
  unsigned cancel_at;
  uint32_t tick_step;
} Fake;

static WifiReserveResult reserve(void *ctx,
                                 const uint8_t id[16],
                                 unsigned slot) {
  Fake *f = ctx;
  assert(slot == f->calls && id[0] == 1);
  ++f->calls;
  f->clock += f->step;
  if (f->after) {
    f->cancel = true;
  }
  if (f->fail) {
    return WIFI_RESERVE_ERROR;
  }
  return slot < f->used ? WIFI_ALREADY_USED : WIFI_RESERVED;
}

static uint32_t ticks(void *ctx) {
  Fake *f = ctx;
  f->clock += f->tick_step;
  return f->clock;
}

static bool cancel(void *ctx) {
  Fake *f = ctx;
  ++f->polls;
  return f->cancel || (f->cancel_at && f->polls >= f->cancel_at);
}

static bool zero(const void *p, size_t n) {
  const uint8_t *b = p;
  for (size_t i = 0; i < n; ++i) {
    if (b[i]) {
      return false;
    }
  }
  return true;
}

static void checksum(uint8_t p[WIFI_AUTH_FILE_SIZE]) {
  assert(
      radio_sha256(p, WIFI_AUTH_FILE_SIZE - 32, p + WIFI_AUTH_FILE_SIZE - 32));
}

static void fixture(uint8_t p[WIFI_AUTH_FILE_SIZE]) {
  memset(p, 0, WIFI_AUTH_FILE_SIZE);
  memcpy(p, "FFM3AUTH", 8);
  p[8] = 1;
  p[9] = 3;
  p[10] = 32;
  p[11] = 1;
  p[12] = 1;
  memcpy(p + 28, "AP!", 3);
  p[60] = 42;
  for (unsigned i = 0; i < 32; ++i) {
    p[92 + 32 * i] = (uint8_t)(i + 1);
  }
  checksum(p);
}

static void plaintext(void) {
  static const uint8_t expected[32] = {
      0xf4, 0x2c, 0x6f, 0xc5, 0x2d, 0xf0, 0xeb, 0xef, 0x9e, 0xbb, 0x4b,
      0x90, 0xb3, 0x8a, 0x5f, 0x90, 0x2e, 0x83, 0xfe, 0x1b, 0x13, 0x5a,
      0x70, 0xe2, 0x3a, 0xed, 0x76, 0x2e, 0x97, 0x10, 0xa1, 0x2e};
  uint8_t p[WIFI_AUTH_FILE_SIZE];
  fixture(p);
  p[9] = 4;
  memcpy(p + 28, "IEEE", 4);
  p[11] = WIFI_AUTH_PASSPHRASE;
  memset(p + 60, 0, 32);
  checksum(p);
  WifiConfig c = {.ssid_length = 4};
  memcpy(c.ssid, "IEEE", 4);
  Fake f = {.clock = UINT32_MAX - 20, .tick_step = 1};
  WifiNonceIo io = {&f, reserve, ticks, cancel, 1};
  WifiAuthMaterial out;
  WifiCredentialResult r;
  assert(wifi_authfile_valid(p, sizeof(p), &c));
  assert(wifi_take_nonce(p, sizeof(p), &c, &io, &out, &r) ==
             WIFI_CREDENTIAL_PASSPHRASE &&
         !f.calls);
  assert(!wifi_take_credentials(
      p, sizeof(p), &c, (const uint8_t *)"password\r\n", 10, &io, &out, &r));
  assert(r.passphrase_derived && r.reserved && !memcmp(out.pmk, expected, 32) &&
         out.nonce[0] == 1);
  // Longest input, spaces retained, optional newline; reject every control,
  // non-ASCII, extra line, bare CR and 64-byte input (not a raw-hex key).
  uint8_t text[66];
  memset(text, ' ', sizeof(text));
  size_t n;
  assert(wifi_passphrase_length(text, 63, &n) && n == 63);
  text[63] = '\r';
  text[64] = '\n';
  assert(wifi_passphrase_length(text, 65, &n) && n == 63);
  assert(!wifi_passphrase_length(text, 66, &n));
  memset(text, 'x', sizeof(text));
  for (unsigned b = 0; b < 256; ++b) {
    if (b < 32 || b > 126) {
      text[2] = (uint8_t)b;
      assert(!wifi_passphrase_length(text, 8, &n));
    }
  }
  memset(text, 'x', sizeof(text));
  assert(!wifi_passphrase_length(text, 64, &n));
  assert(!wifi_passphrase_length(text, 7, &n));
  text[8] = '\r';
  assert(!wifi_passphrase_length(text, 9, &n));
  text[8] = '\n';
  text[9] = '\n';
  assert(!wifi_passphrase_length(text, 10, &n));
  for (unsigned at = 1; at <= 259; at += 43) {
    f = (Fake){.cancel_at = at};
    assert(
        wifi_take_credentials(
            p, sizeof(p), &c, (const uint8_t *)"password", 8, &io, &out, &r) ==
        WIFI_CREDENTIAL_CANCELLED);
    assert(zero(&out, sizeof(out)) && !r.passphrase_derived);
    if (at > 2) {
      assert(r.reserved);
    }
  }
  f = (Fake){.tick_step = 1000};
  assert(wifi_take_credentials(
             p, sizeof(p), &c, (const uint8_t *)"password", 8, &io, &out, &r) ==
         WIFI_CREDENTIAL_TIMEOUT);
  assert(r.reserved && !r.passphrase_derived && zero(&out, sizeof(out)));
  p[60] = 1;
  checksum(p);
  assert(!wifi_authfile_valid(p, sizeof(p), &c)); /* No silent fallback PMK. */
  fixture(p);
  c.ssid_length = 3;
  memcpy(c.ssid, "AP!", 3);
  f = (Fake){0};
  assert(wifi_take_credentials(
             p, sizeof(p), &c, (const uint8_t *)"password", 8, &io, &out, &r) ==
         WIFI_CREDENTIAL_ARGUMENT);
  assert(!f.calls && zero(&out, sizeof(out)));
}

static bool device_word(void *ctx, unsigned lane, uint32_t *out) {
  Fake *f = ctx;
  assert(lane == (f->calls & 1));
  *out = ++f->calls;
  return !f->fail;
}

static void device_credentials(void) {
  Fake f = {0}, e = {0};
  WifiNonceIo io = {&f, reserve, ticks, cancel, 1};
  WifiEntropyIo entropy = {&e, device_word, ticks, cancel, 1};
  WifiConfig c = {.ssid_length = 4, .plaintext_credentials = true};
  memcpy(c.ssid, "IEEE", 4);
  WifiAuthMaterial out;
  WifiCredentialResult r;
  assert(!wifi_device_credentials(
      NULL, 0, &c, (const uint8_t *)"password", 8, &io, &entropy, &out, &r));
  uint8_t expected[32];
  assert(!wifi_derive_pmk(
      (const uint8_t *)"password", 8, c.ssid, 4, &io, expected));
  assert(!memcmp(out.pmk, expected, 32) && r.device_nonce &&
         r.passphrase_derived && !r.reserved && r.slot == 255);
  assert(e.calls == 64 && !f.calls && !zero(out.nonce, 32));
  e = (Fake){.fail = 1};
  assert(wifi_device_credentials(NULL,
                                 0,
                                 &c,
                                 (const uint8_t *)"password",
                                 8,
                                 &io,
                                 &entropy,
                                 &out,
                                 &r) == WIFI_CREDENTIAL_ENTROPY);
  assert(r.entropy.error == WIFI_ENTROPY_IO && !r.device_nonce &&
         zero(&out, sizeof(out)) && !f.calls);
  e = (Fake){0};
  assert(
      wifi_device_credentials(NULL, 0, &c, NULL, 0, &io, &entropy, &out, &r) ==
          WIFI_CREDENTIAL_PASSPHRASE &&
      !e.calls);
  uint8_t p[WIFI_AUTH_FILE_SIZE];
  fixture(p);
  c.plaintext_credentials = false;
  c.ssid_length = 3;
  memcpy(c.ssid, "AP!", 3);
  assert(!wifi_device_credentials(
      p, sizeof(p), &c, NULL, 0, &io, &entropy, &out, &r));
  assert(out.pmk[0] == 42 && r.device_nonce && !r.reserved &&
         !r.passphrase_derived && !f.calls);
  assert(memcmp(out.nonce, p + 92, 32)); /* Host pool is never used. */
  e = (Fake){.cancel = true};
  assert(wifi_device_credentials(
             p, sizeof(p), &c, NULL, 0, &io, &entropy, &out, &r) ==
         WIFI_CREDENTIAL_ENTROPY);
  assert(zero(&out, sizeof(out)) && !r.device_nonce);
  e = (Fake){0};
  assert(!wifi_inline_credentials(
      &c, NULL, 0, p + 60, NULL, &io, &entropy, &out, &r));
  assert(!memcmp(out.pmk, p + 60, 32) && r.device_nonce &&
         !r.passphrase_derived && !r.reserved);
  e = (Fake){0};
  assert(wifi_inline_credentials(&c,
                                 (const uint8_t *)"password",
                                 8,
                                 p + 60,
                                 NULL,
                                 &io,
                                 &entropy,
                                 &out,
                                 &r) == WIFI_CREDENTIAL_ARGUMENT);
  assert(zero(&out, sizeof(out)) && !e.calls);
  assert(wifi_inline_credentials(
             &c, NULL, 0, NULL, NULL, &io, &entropy, &out, &r) ==
         WIFI_CREDENTIAL_ARGUMENT);
  assert(zero(&out, sizeof(out)));
  c.ssid[0] = 'X';
  e = (Fake){0};
  assert(wifi_device_credentials(
             p, sizeof(p), &c, NULL, 0, &io, &entropy, &out, &r) ==
             WIFI_CREDENTIAL_FORMAT &&
         !e.calls);
}

static void open_credentials(void) {
  Fake clock = {0}, device = {0};
  WifiNonceIo io = {&clock, reserve, ticks, cancel, 1};
  WifiEntropyIo entropy = {&device, device_word, ticks, cancel, 1};
  WifiConfig config = {.ssid_length = 3,
                       .ssid = {'A', 'P', '!'},
                       .security = WIFI_SECURITY_OPEN};
  WifiAuthMaterial material;
  WifiCredentialResult result;
  assert(!wifi_inline_credentials(
      &config, NULL, 0, NULL, NULL, &io, &entropy, &material, &result));
  assert(result.device_nonce && !zero(material.nonce, 32));
  assert(zero(material.pmk, 32) && zero(material.wep_key, 16));
  WifiAuth auth;
  assert(wifi_auth_from_credentials(&auth, &config, &material));
  assert(!wifi_auth_ready(&auth) && !wifi_auth_action(&auth));
  assert(wifi_auth_receive(
             &auth, (uint8_t[99]){0}, 99, (uint8_t[6]){2}, (uint8_t[6]){4}) ==
         WIFI_AUTH_ARGUMENT);
  assert(!auth.sm && !auth.result.key_mask);
  wifi_auth_clear(&auth);
  uint8_t unused_key[32] = {1};
  assert(wifi_inline_credentials(&config,
                                 NULL,
                                 0,
                                 unused_key,
                                 NULL,
                                 &io,
                                 &entropy,
                                 &material,
                                 &result) == WIFI_CREDENTIAL_ARGUMENT);
  assert(zero(&material, sizeof(material)));
  device = (Fake){.fail = 1};
  assert(wifi_inline_credentials(
             &config, NULL, 0, NULL, NULL, &io, &entropy, &material, &result) ==
         WIFI_CREDENTIAL_ENTROPY);
  assert(zero(&material, sizeof(material)));
}

// Exercise the production parser -> retained material -> config erasure ->
// delayed auth handoff. Both startup and reload use this sequence. Changing the
// synthetic key between attempts also detects accidental reuse of the old key.
static void wep_credential_lifetime(void) {
  static const unsigned sizes[] = {5, 13, 16};
  WifiAuthMaterial material;
  WifiAuth auth = {0};
  for (unsigned length = 0; length < 3; ++length) {
    for (unsigned slot = 0; slot < 4; ++slot) {
      for (unsigned attempt = 0; attempt < 2; ++attempt) {
        uint8_t expected[16] = {0};
        char hex[33] = {0}, ini[512];
        for (unsigned byte = 0; byte < sizes[length]; ++byte) {
          expected[byte] = (uint8_t)(byte + 1 + attempt * 32);
          snprintf(hex + 2 * byte, 3, "%02x", expected[byte]);
        }
        snprintf(
            ini,
            sizeof(ini),
            "schema=firmftp-v1\nssid=public-test\n"
            "wifi_security=wep\nwifi_wep_key_hex=%s\nwifi_wep_key_index=%u\n"
            "mode=ftp\nexport_root=sd:/ftp/\nallow_log_write=1\n"
            "username=test\npassword=public-test-password\n"
            "port=2121\npassive_first=50010\npassive_last=50073\n"
            "max_sessions=4\nallow_writes=0\n",
            hex,
            slot);
        FirmftpConfig settings;
        assert(firmftp_config((const uint8_t *)ini, strlen(ini), &settings));
        WifiConfig config = settings.wifi;
        Fake clock = {0}, device = {0};
        WifiNonceIo io = {&clock, reserve, ticks, cancel, 1};
        WifiEntropyIo entropy = {&device, device_word, ticks, cancel, 1};
        WifiCredentialResult result;
        assert(!wifi_inline_credentials(&config,
                                        NULL,
                                        0,
                                        NULL,
                                        settings.wep_key,
                                        &io,
                                        &entropy,
                                        &material,
                                        &result));
        firmftp_config_clear_key(&settings);
        assert(zero(settings.wep_key, sizeof(settings.wep_key)));
        assert(zero(settings.pmk, sizeof(settings.pmk)));
        assert(zero(settings.passphrase, sizeof(settings.passphrase)));
        assert(!memcmp(material.wep_key, expected, sizeof(expected)));
        assert(zero(material.pmk, sizeof(material.pmk)) && result.device_nonce);
        assert(wifi_auth_from_credentials(&auth, &config, &material));
        wifi_secret_clear(&material, sizeof(material));
        const WifiAuthAction *action = wifi_auth_action(&auth);
        assert(action && action->kind == WIFI_ACTION_KEY &&
               action->bytes == 51);
        assert(action->data[0] == slot && action->data[3] == sizes[length]);
        assert(!memcmp(action->data + 12, expected, sizes[length]));
        wifi_auth_action_done(&auth);
        assert(!wifi_auth_action(&auth) && wifi_auth_ready(&auth));
        assert(zero(auth.actions, sizeof(auth.actions)));
        wifi_auth_clear(&auth);
        assert(zero(&material, sizeof(material)));

        // No retained key survives an entropy failure or a cancelled retry.
        for (unsigned failure = 0; failure < 2; ++failure) {
          device = (Fake){.fail = !failure, .cancel = failure};
          memset(&material, 0xa5, sizeof(material));
          assert(wifi_inline_credentials(&config,
                                         NULL,
                                         0,
                                         NULL,
                                         expected,
                                         &io,
                                         &entropy,
                                         &material,
                                         &result) == WIFI_CREDENTIAL_ENTROPY);
          assert(zero(&material, sizeof(material)));
        }
        // Missing, mixed-mode or invalid-size keys fail before entropy reads.
        device = (Fake){0};
        assert(wifi_inline_credentials(&config,
                                       NULL,
                                       0,
                                       NULL,
                                       NULL,
                                       &io,
                                       &entropy,
                                       &material,
                                       &result) == WIFI_CREDENTIAL_ARGUMENT);
        assert(wifi_inline_credentials(&config,
                                       NULL,
                                       0,
                                       (uint8_t[32]){0},
                                       expected,
                                       &io,
                                       &entropy,
                                       &material,
                                       &result) == WIFI_CREDENTIAL_ARGUMENT);
        config.wep_key_size = 12;
        assert(wifi_inline_credentials(&config,
                                       NULL,
                                       0,
                                       NULL,
                                       expected,
                                       &io,
                                       &entropy,
                                       &material,
                                       &result) == WIFI_CREDENTIAL_ARGUMENT);
        assert(!device.calls && zero(&material, sizeof(material)));
        assert(!wifi_auth_from_credentials(&auth, &config, &material));
        assert(zero(auth.actions, sizeof(auth.actions)) && !auth.action_count);
      }
    }
  }
}

int main(int argc, char **argv) {
  if (argc == 3 && !strcmp(argv[1], "--derive-public-fixture")) {
    // Test-only adapter: synthetic inputs supplied by Python/hashlib.
    uint8_t data[98], out[32];
    FILE *file = fopen(argv[2], "rb");
    assert(file);
    size_t n = fread(data, 1, sizeof(data), file);
    assert(!ferror(file));
    assert(!fclose(file));
    assert(n >= 2 && n == 2u + data[0] + data[1] && data[0] <= 32 &&
           data[1] <= 63);
    Fake f = {0};
    WifiNonceIo io = {&f, reserve, ticks, cancel, 1};
    assert(!wifi_derive_pmk(
        data + 2 + data[0], data[1], data + 2, data[0], &io, out));
    assert(fwrite(out, 1, 32, stdout) == 32);
    return 0;
  }
  if (argc == 2) {
    // Cross-language check using public Python-generated test material.
    uint8_t data[WIFI_AUTH_FILE_SIZE + 1];
    FILE *file = fopen(argv[1], "rb");
    assert(file);
    size_t n = fread(data, 1, sizeof(data), file);
    assert(!ferror(file));
    assert(!fclose(file));
    WifiConfig config = {.ssid_length = 4};
    memcpy(config.ssid, "IEEE", 4);
    assert(n == WIFI_AUTH_FILE_SIZE && wifi_authfile_valid(data, n, &config));
    wifi_secret_clear(data, sizeof(data));
    return 0;
  }
  assert(argc == 1);
  plaintext();
  device_credentials();
  wep_credential_lifetime();
  open_credentials();
  uint8_t p[WIFI_AUTH_FILE_SIZE];
  fixture(p);
  WifiConfig c = {.ssid_length = 3};
  memcpy(c.ssid, "AP!", 3);
  Fake f = {0};
  WifiNonceIo io = {&f, reserve, ticks, cancel, 1};
  WifiAuthMaterial out;
  WifiCredentialResult r;
  assert(wifi_authfile_valid(p, sizeof(p), &c));
  assert(!wifi_take_nonce(p, sizeof(p), &c, &io, &out, &r));
  assert(f.calls == 1 && r.reserved && r.slot == 0 && out.pmk[0] == 42 &&
         out.nonce[0] == 1);
  f = (Fake){.used = 31, .clock = UINT32_MAX - 10, .step = 1};
  assert(!wifi_take_nonce(p, sizeof(p), &c, &io, &out, &r) && r.slot == 31 &&
         f.calls == 32);
  f = (Fake){.used = 32};
  assert(wifi_take_nonce(p, sizeof(p), &c, &io, &out, &r) ==
             WIFI_CREDENTIAL_EXHAUSTED &&
         f.calls == 32 && zero(&out, sizeof(out)));
  f = (Fake){.fail = 1};
  assert(wifi_take_nonce(p, sizeof(p), &c, &io, &out, &r) ==
             WIFI_CREDENTIAL_IO &&
         f.calls == 1 && zero(&out, sizeof(out)));
  f = (Fake){.cancel = true};
  assert(wifi_take_nonce(p, sizeof(p), &c, &io, &out, &r) ==
             WIFI_CREDENTIAL_CANCELLED &&
         !f.calls && zero(&out, sizeof(out)));
  f = (Fake){.after = true};
  assert(wifi_take_nonce(p, sizeof(p), &c, &io, &out, &r) ==
             WIFI_CREDENTIAL_CANCELLED &&
         f.calls == 1 && r.reserved && zero(&out, sizeof(out)));
  f = (Fake){.step = 5000};
  assert(wifi_take_nonce(p, sizeof(p), &c, &io, &out, &r) ==
             WIFI_CREDENTIAL_TIMEOUT &&
         r.reserved && zero(&out, sizeof(out)));
  f = (Fake){.used = 32, .step = 2500};
  assert(wifi_take_nonce(p, sizeof(p), &c, &io, &out, &r) ==
             WIFI_CREDENTIAL_TIMEOUT &&
         f.calls == 2 && zero(&out, sizeof(out)));
  for (size_t n = 0; n < sizeof(p); ++n) {
    assert(!wifi_authfile_valid(p, n, &c));
  }
  assert(!wifi_authfile_valid(p, sizeof(p) + 1, &c));
  for (unsigned i = 0; i < sizeof(p); ++i) {
    p[i] ^= 1;
    assert(!wifi_authfile_valid(p, sizeof(p), &c));
    p[i] ^= 1;
  }
  const unsigned fields[] = {0, 8, 9, 10, 11, 28, 31, 60, 92};
  for (size_t i = 0; i < sizeof(fields) / sizeof(*fields); ++i) {
    fixture(p);
    p[fields[i]] ^= p[fields[i]] ? p[fields[i]] : 1;
    checksum(p);
    f = (Fake){0};
    assert(wifi_take_nonce(p, sizeof(p), &c, &io, &out, &r) ==
               WIFI_CREDENTIAL_FORMAT &&
           !f.calls && zero(&out, sizeof(out)));
  }
  fixture(p);
  memcpy(p + 124, p + 92, 32);
  checksum(p);
  assert(!wifi_authfile_valid(p, sizeof(p), &c));
  fixture(p);
  c.ssid[0] = 'B';
  assert(!wifi_authfile_valid(p, sizeof(p), &c));
  c.ssid[0] = 'A';
  io.ticks_per_ms = UINT32_MAX;
  assert(wifi_take_nonce(p, sizeof(p), &c, &io, &out, &r) ==
             WIFI_CREDENTIAL_ARGUMENT &&
         zero(&out, sizeof(out)));
  puts(
      "Wi-Fi credentials: digest/SSID/nonce bounds, durable reservation "
      "ordering, exhaustion, I/O/cancel/timeouts and wrap passed");
}
