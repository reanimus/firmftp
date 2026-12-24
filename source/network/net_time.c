/* SPDX-License-Identifier: GPL-3.0-only */
#include "net_time.h"
#include "net_ip.h"
#include "lwip/apps/sntp.h"
#include "lwip/dns.h"
#include "lwip/pbuf.h"
#include "lwip/netif.h"
#include <string.h>

enum {
  kAttemptPauseMs = 60000,
  kDeclinedPauseMs = 3600000
};

static NetTimeResult result;
static uint32_t now, started, last_start, sent_at, generation, nonce[2];
static bool attempted;
// A kiss-of-death reply asks this client to stay away from that service.
static bool declined[NET_TIME_SOURCES];
static uint32_t declined_at[NET_TIME_SOURCES];
// Both operators publish one name that spreads clients across their servers.
// The NTP Pool asks software to use a registered vendor zone rather than the
// general pool.ntp.org names (https://www.ntppool.org/en/vendors.html). This
// project's approved zone is the single name below; it has no numbered
// 0-3 hosts.
static const struct {
  const char *name, *host;
} sources[NET_TIME_SOURCES] = {
    [NET_TIME_CLOUDFLARE] = {"Cloudflare", "time.cloudflare.com"},
    [NET_TIME_POOL] = {"NTP Pool", "firmftp.pool.ntp.org"},
};

const char *net_time_source_name(NetTimeSource source) {
  return source < NET_TIME_SOURCES ? sources[source].name : NULL;
}

const char *net_time_source_host(NetTimeSource source) {
  return source < NET_TIME_SOURCES ? sources[source].host : NULL;
}

static bool pending(void) {
  return result.state == NET_TIME_RESOLVING || result.state == NET_TIME_WAITING;
}

static uint32_t read32(const uint8_t *p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 |
         p[3];
}

// RTC stores 2000..2099. Unfold the 2036 NTP era without trusting an unset RTC.
// That supported interval is shorter than one era, so the answer is unique.
static int64_t unix_seconds(uint32_t seconds) {
  return seconds >= 3155673600u ? (int64_t)seconds - 2208988800ll
                                : (int64_t)seconds + 2085978496ll;
}

void net_time_nonce(int32_t *seconds, uint32_t *fraction) {
  // Request matching only, not authentication. NTP servers echo these words;
  // they need not be derived from a valid wall clock. Independent from WPA RNG.
  sent_at = now;
  nonce[0] = net_ip_random();
  nonce[1] = net_ip_random();
  *seconds = (int32_t)nonce[0];
  *fraction = nonce[1];
}

bool net_time_validate(struct pbuf *packet) {
  uint8_t reply[48];
  if (result.state != NET_TIME_WAITING || (uint32_t)(now - sent_at) > 3000 ||
      packet->tot_len != sizeof(reply) ||
      pbuf_copy_partial(packet, reply, sizeof(reply), 0) != sizeof(reply)) {
    return false;
  }
  unsigned version = (reply[0] >> 3) & 7;
  if ((version != 3 && version != 4) || (reply[0] & 7) != 4 ||
      read32(reply + 24) != nonce[0] || read32(reply + 28) != nonce[1]) {
    return false;
  }
  if (reply[1] == 0) {
    // Honor all request-matching KoD replies without retrying.
    // This is correlation, not cryptographic server authentication.
    result.state = NET_TIME_FAILED;
    result.message = "Time server declined; try later";
    declined[result.source] = true;
    declined_at[result.source] = last_start;
    return false;
  }
  if ((reply[0] >> 6) == 3 || reply[1] > 15 ||
      !(read32(reply + 40) | read32(reply + 44)) ||
      !(read32(reply + 32) | read32(reply + 36))) {
    return false;
  }
  int64_t sent = unix_seconds(read32(reply + 40));
  int64_t received = unix_seconds(read32(reply + 32));
  return sent >= 946684800ll && sent < 4102444800ll && received <= sent &&
         sent - received <= 1 && read32(reply + 8) <= (16u << 16);
}

void net_time_received(uint32_t seconds, uint32_t fraction) {
  if (result.state != NET_TIME_WAITING) {
    return;
  }
  // The RTC has whole-second precision. Round the server's transmit time;
  // no clock discipline or sub-second accuracy is claimed.
  result.utc = unix_seconds(seconds) + (fraction >= 0x80000000u);
  if (result.utc >= 4102444800ll) {
    result.state = NET_TIME_FAILED;
    result.message = "Time is outside the clock range";
  } else {
    result.state = NET_TIME_RECEIVED;
    result.message = "Updating clock...";
  }
}

static void resolved(const char *name,
                     const ip_addr_t *address,
                     void *argument) {
  (void)name;
  if ((uintptr_t)argument != generation || result.state != NET_TIME_RESOLVING ||
      !net_ip_result()->ready) {
    return;
  }
  if (!address || !IP_IS_V4(address) || !ip4_addr1(ip_2_ip4(address)) ||
      ip4_addr1(ip_2_ip4(address)) == 127 ||
      ip4_addr1(ip_2_ip4(address)) >= 224 || !netif_default ||
      ip4_addr_isbroadcast(ip_2_ip4(address), netif_default)) {
    result.state = NET_TIME_FAILED;
    result.message = "Time server lookup failed";
    return;
  }
  sntp_setserver(0, address);
  result.state = NET_TIME_WAITING;
  result.message = "Contacting time server...";
  sntp_init();
  if (!sntp_enabled()) {
    result.state = NET_TIME_FAILED;
    result.message = "Time service unavailable";
  }
}

bool net_time_available(uint32_t now_ms, NetTimeSource source) {
  return source < NET_TIME_SOURCES && net_ip_result()->ready && !pending() &&
         result.state != NET_TIME_RECEIVED &&
         (!attempted || (uint32_t)(now_ms - last_start) >= kAttemptPauseMs) &&
         (!declined[source] ||
          (uint32_t)(now_ms - declined_at[source]) >= kDeclinedPauseMs);
}

bool net_time_start(uint32_t now_ms, NetTimeSource source) {
  if (!net_time_available(now_ms, source)) {
    return false;
  }
  sntp_stop();
  now = started = last_start = now_ms;
  attempted = true;
  declined[source] = false;
  // DNS callbacks cannot be revoked. Static state plus an attempt generation
  // makes late replies harmless, including after reconnect or a later request.
  if (++generation == 0) {
    ++generation;
  }
  result = (NetTimeResult){.state = NET_TIME_RESOLVING,
                           .source = source,
                           .message = "Looking up time server..."};
  const char *host = sources[source].host;
  ip_addr_t address;
  err_t error = dns_gethostbyname(
      host, &address, resolved, (void *)(uintptr_t)generation);
  if (error == ERR_OK) {
    resolved(host, &address, (void *)(uintptr_t)generation);
  } else if (error != ERR_INPROGRESS) {
    resolved(host, NULL, (void *)(uintptr_t)generation);
  }
  return true;
}

void net_time_poll(uint32_t now_ms) {
  now = now_ms;
  // Retire elapsed pauses here so a wrapped millisecond counter, about every
  // seven weeks, cannot bring an old one back.
  if (attempted && (uint32_t)(now - last_start) >= kAttemptPauseMs &&
      !pending() && result.state != NET_TIME_RECEIVED) {
    attempted = false;
  }
  for (unsigned source = 0; source < NET_TIME_SOURCES; ++source) {
    if (declined[source] &&
        (uint32_t)(now - declined_at[source]) >= kDeclinedPauseMs) {
      declined[source] = false;
    }
  }
  if ((pending() || result.state == NET_TIME_RECEIVED) &&
      !net_ip_result()->ready) {
    net_time_cancel();
  } else if (pending() && (uint32_t)(now - started) >= 20000) {
    result.state = NET_TIME_FAILED;
    result.message = "Time sync timed out; try again";
  }
  // Outside receive/timer callbacks: upstream schedules its next poll after
  // invoking the time hook. Remove that timer and PCB only once it returns.
  if (!pending()) {
    sntp_stop();
  }
}

void net_time_cancel(void) {
  if (pending() || result.state == NET_TIME_RECEIVED) {
    result.state = NET_TIME_CANCELLED;
    result.message = "Time sync cancelled";
  }
  sntp_stop();
}

const NetTimeResult *net_time_result(void) {
  return &result;
}

bool net_time_take(int64_t *utc) {
  if (result.state != NET_TIME_RECEIVED || !net_ip_result()->ready) {
    return false;
  }
  *utc = result.utc;
  return true;  // Caller immediately records the RTC outcome with applied().
}

void net_time_applied(bool success) {
  result.state = success ? NET_TIME_SYNCED : NET_TIME_CLOCK_FAILED;
  result.message = success ? "Clock synced" : "Clock update failed";
}
