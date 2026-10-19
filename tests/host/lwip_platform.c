/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>

__attribute__((noreturn)) void net_ip_assert(const char *file, int line) {
  fprintf(stderr, "lwIP assertion at %s:%d\n", file, line);
  abort();
}
