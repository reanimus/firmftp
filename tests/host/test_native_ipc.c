// Exercise the actual synchronous senders with literal wire expectations.
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../source/arm11/filesystem_ipc.c"
#include "../../source/arm11/clock_native.c"
#include "../../source/arm11/wifi_credentials_native.c"
#include "../../source/crypto_native.c"

static bool entropy_busy;
static unsigned entropy_polls;
static u32 expected_command;
static u32 expected_words[6];
static unsigned expected_count;
static u32 reply;
static unsigned calls;
static unsigned cleans;
static bool rtc_valid = true;
static unsigned rtc_reads, rtc_writes;
static bool rtc_write_ok = true, rtc_use_written;
static RtcTimeDate rtc_written;
static bool expect_fault;
static jmp_buf fault_return;

static u32 address(const void *p) {
  return (u32)(uintptr_t)p;
}

static void expect(u32 command, unsigned count, const u32 *words) {
  expected_command = command;
  expected_count = count;
  memcpy(expected_words, words, count * sizeof(*words));
}

u32 PXI_sendCmd(u32 command, const u32 *words, u32 count) {
  assert(command == expected_command && count == expected_count);
  assert(!memcmp(words, expected_words, count * sizeof(*words)));
  ++calls;
  if (command == IPC_CMD9_PRNG_GET_RAND0 ||
      command == IPC_CMD9_PRNG_GET_RAND1) {
    // The receiver may have written private output even when reporting failure.
    for (unsigned i = 0; i < 8; ++i) {
      assert(random_word[i] == 0);
      random_word[i] = 0x12340000 + i;
    }
  } else if (command == IPC_CMD9_FCLOCK) {
    // Clock must be populated and cleaned before registering its address.
    assert(cleans && fat_clock[0]);
  }
  return reply;
}

bool PXI_beginCmd(u32 command, const u32 *words, u32 count) {
  if (entropy_busy) {
    return false;
  }
  PXI_sendCmd(command, words, count);
  entropy_polls = 0;
  return true;
}

bool PXI_pollCmd(u32 *result) {
  if (++entropy_polls < 3) {
    return false;
  }
  *result = reply;
  return true;
}

void mbedtls_platform_zeroize(void *buffer, size_t size) {
  memset(buffer, 0, size);
}

static unsigned clock_cleans, clock_syncs;
void new3ds_outer_sync(void) {
  assert(++clock_syncs == clock_cleans);
}

void cleanDCacheRange(const void *p, size_t bytes) {
  assert(bytes == 32 && ((uintptr_t)p & 31) == 0);
  if (p == random_word) {
    for (unsigned i = 0; i < 8; ++i) {
      assert(random_word[i] == 0);
    }
  } else {
    assert(p == fat_clock);
    ++clock_cleans;
  }
  ++cleans;
}

bool MCU_getRtcTimeDate(RtcTimeDate *rtc) {
  ++rtc_reads;
  *rtc = (RtcTimeDate){.sec = 0x56,
                       .min = 0x34,
                       .hour = 0x12,
                       .day = 0x02,
                       .mon = 0x12,
                       .year = 0x26};
  if (rtc_use_written) {
    *rtc = rtc_written;
  }
  return rtc_valid;
}
bool MCU_setRtcTimeDate(const RtcTimeDate *rtc) {
  ++rtc_writes;
  rtc_written = *rtc;
  return rtc_write_ok;
}

uint32_t platform_ticks(void) {
  return 123;
}
uint32_t platform_ticks_per_ms(void) {
  return 1;
}
void platform_fault(const char *message) {
  assert(expect_fault && !strcmp(message, "FS_CLOCK_SETUP"));
  longjmp(fault_return, 1);
}
void wifi_secret_clear(void *p, size_t bytes) {
  memset(p, 0, bytes);
}

// Credential derivation has its own real-core tests. This seam leaves this
// test focused on the native random getter and its cache/erasure contract.
WifiCredentialError wifi_inline_credentials(const WifiConfig *config,
                                            const uint8_t *psk,
                                            size_t psk_bytes,
                                            const uint8_t *pmk,
                                            const uint8_t *wep_key,
                                            const WifiCredentialIo *io,
                                            const WifiEntropyIo *entropy,
                                            WifiAuthMaterial *material,
                                            WifiCredentialResult *result) {
  (void)config;
  (void)psk;
  (void)psk_bytes;
  (void)pmk;
  (void)wep_key;
  (void)io;
  (void)entropy;
  (void)material;
  (void)result;
  abort();
}

static void test_filesystem_words(void) {
  // Fake addresses are compared only, never dereferenced by the PXI seam.
  FHandle *handle = (FHandle *)(uintptr_t)0x20000000;
  u32 *count = (u32 *)(uintptr_t)0x20000020;
  void *buffer = (void *)(uintptr_t)0x20000100;
  FILINFO *info = buffer;
  const char path[] = "sdmc:/3ds/firmftp/firmftp.ini";
  const char renamed[] = "sdmc:/test-renamed";
  reply = RES_FR_DISK_ERR;
  unsigned before = calls;
  expect(IPC_CMD9_FMOUNT, 1, (u32[]){0});
  assert(fMount(0) == reply);
  expect(IPC_CMD9_FUNMOUNT, 1, (u32[]){0});
  assert(fUnmount(0) == reply);
  expect(IPC_CMD9_FGETFREE, 3, (u32[]){address(buffer), 8, 0});
  assert(fGetFree(0, buffer) == reply);
  expect(IPC_CMD9_FOPEN,
         5,
         (u32[]){address(path), sizeof(path), address(handle), 4, FA_READ});
  assert(fOpen(handle, path, FA_READ) == reply);
  expect(
      IPC_CMD9_FREAD, 5, (u32[]){address(buffer), 1536, address(count), 4, 7});
  assert(fRead(7, buffer, 1536, count) == reply);
  expect(
      IPC_CMD9_FWRITE, 5, (u32[]){address(buffer), 17, address(count), 4, 8});
  assert(fWrite(8, buffer, 17, count) == reply);
  expect(IPC_CMD9_FSYNC, 1, (u32[]){8});
  assert(fSync(8) == reply);
  expect(IPC_CMD9_FLSEEK, 2, (u32[]){7, 0xabcdef01});
  assert(fLseek(7, 0xabcdef01) == reply);
  expect(IPC_CMD9_FTELL, 1, (u32[]){7});
  assert(fTell(7) == reply);
  expect(IPC_CMD9_FSIZE, 1, (u32[]){7});
  assert(fSize(7) == reply);
  expect(IPC_CMD9_FCLOSE, 1, (u32[]){7});
  assert(fClose(7) == reply);
  expect(IPC_CMD9_FSTAT,
         4,
         (u32[]){address(path), sizeof(path), address(info), sizeof(*info)});
  assert(fStat(path, info) == reply);
  expect(IPC_CMD9_FCHDIR, 2, (u32[]){address(path), sizeof(path)});
  assert(fChdir(path) == reply);
  expect(IPC_CMD9_FOPEN_DIR,
         4,
         (u32[]){address(path), sizeof(path), address(handle), 4});
  assert(fOpenDir(handle, path) == reply);
  expect(IPC_CMD9_FREAD_DIR,
         6,
         (u32[]){address(info), 3 * sizeof(*info), address(count), 4, 2, 3});
  assert(fReadDir(2, info, 3, count) == reply);
  expect(IPC_CMD9_FCLOSE_DIR, 1, (u32[]){2});
  assert(fCloseDir(2) == reply);
  expect(IPC_CMD9_FMKDIR, 2, (u32[]){address(path), sizeof(path)});
  assert(fMkdir(path) == reply);
  expect(
      IPC_CMD9_FRENAME,
      4,
      (u32[]){address(path), sizeof(path), address(renamed), sizeof(renamed)});
  assert(fRename(path, renamed) == reply);
  expect(IPC_CMD9_FUNLINK, 2, (u32[]){address(path), sizeof(path)});
  assert(fUnlink(path) == reply);
  assert(calls == before + 19);
}

static void test_clock_registration(void) {
  reply = 0;
  expect(IPC_CMD9_FCLOCK, 1, (u32[]){address(fat_clock)});
  clock_native_configure(-480);
  assert(clock_syncs && clock_syncs == clock_cleans);
  int64_t seconds;
  assert(clock_native_utc(&seconds));
  assert(fat_clock[0] == ftp_utc_fat(seconds, -480));
  static uint8_t zone_bytes[TIMEZONE_FILE_MAX];
  TimeZone zone;
  char zone_path[128];
  snprintf(zone_path,
           sizeof(zone_path),
           "build/tzdb/%s/zoneinfo/America/Los_Angeles",
           timezone_version());
  FILE *file = fopen(zone_path, "rb");
  assert(file);
  size_t length = fread(zone_bytes, 1, sizeof(zone_bytes), file);
  fclose(file);
  assert(timezone_parse(&zone, zone_bytes, length));
  clock_native_timezone(&zone);
  clock_native_configure(0);
  assert(fat_clock[0] == ftp_zone_utc_fat(seconds, 0, &zone));
  unsigned before = rtc_reads;
  clock_native_apply_timezone(NULL, 330);
  assert(fat_clock[0] == ftp_utc_fat(seconds, 330));
  clock_native_apply_timezone(&zone, 0);
  assert(fat_clock[0] == ftp_zone_utc_fat(seconds, 0, &zone));
  clock_native_apply_timezone(NULL, 0);
  clock_native_poll(999);
  assert(rtc_reads == before);
  rtc_valid = false;
  clock_native_poll(1000);
  assert(!clock_native_utc(&seconds) && fat_clock[0] == 0);
  rtc_valid = true;
  rtc_use_written = true;
  assert(ftp_calendar(2040, 2, 29, 12, 34, 56, &seconds));
  assert(clock_native_set_utc(seconds, 1234));
  assert(rtc_written.year == 0x40 && rtc_written.mon == 2 &&
         rtc_written.day == 0x29 && rtc_written.hour == 0x12 &&
         rtc_written.min == 0x34 && rtc_written.sec == 0x56 &&
         rtc_written.unused == 0);
  assert(fat_clock[0] == ftp_utc_fat(seconds, 0));
  unsigned writes = rtc_writes;
  assert(!clock_native_set_utc(946684799, 1234));
  assert(!clock_native_set_utc(4102444800ll, 1234));
  assert(rtc_writes == writes);
  rtc_write_ok = false;
  assert(!clock_native_set_utc(seconds, 2000));
  rtc_write_ok = true;
  rtc_valid = false;
  assert(!clock_native_set_utc(seconds, 2100));
  assert(!clock_native_utc(&seconds) && fat_clock[0] == 0);
  rtc_valid = true;
  rtc_use_written = false;
  reply = RES_FR_DISK_ERR;
  expect_fault = true;
  if (!setjmp(fault_return)) {
    clock_native_configure(0);
    assert(false);
  }
  expect_fault = false;
}

static void test_entropy_words(void) {
  for (unsigned lane = 0; lane < 2; ++lane) {
    for (unsigned failure = 0; failure < 2; ++failure) {
      reply = failure ? RES_FR_DISK_ERR : 0;
      expect(lane ? IPC_CMD9_PRNG_GET_RAND1 : IPC_CMD9_PRNG_GET_RAND0,
             2,
             (u32[]){address(random_word), 32});
      u32 output = 0xdeadbeef;
      unsigned before = cleans;
      assert(crypto_native_read(NULL, lane, &output) == !failure);
      assert(output == (failure ? 0xdeadbeef : 0x12340000));
      assert(cleans == before + 1);
    }
  }
  unsigned before = calls;
  u32 output = 0xdeadbeef;
  assert(!crypto_native_read(NULL, 2, &output));
  assert(output == 0xdeadbeef && calls == before);
  entropy_busy = true;
  assert(!crypto_native_read(NULL, 0, &output));
  assert(output == 0xdeadbeef && calls == before);
  uint8_t entropy_output[128];
  memset(entropy_output, 0xa5, sizeof(entropy_output));
  size_t estimate_bits = 99;
  assert(mbedtls_platform_get_entropy(
             0, &estimate_bits, entropy_output, sizeof(entropy_output)) ==
         PSA_ERROR_INSUFFICIENT_ENTROPY);
  assert(estimate_bits == 0 && calls == before);
  for (unsigned i = 0; i < sizeof(entropy_output); ++i) {
    assert(entropy_output[i] == 0);
  }
  entropy_busy = false;
}

int main(void) {
  test_filesystem_words();
  test_clock_registration();
  test_entropy_words();
  puts(
      "Native synchronous IPC: literal wire layouts, error propagation, clock "
      "cache and entropy erasure PASS");
}
