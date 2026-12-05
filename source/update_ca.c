/* SPDX-License-Identifier: GPL-3.0-only */
#include <stddef.h>
#include "update_ca.h"

// Build-owned immutable trust roots. No SD/config/network source can replace
// these. The selected public certificates retain their MPL-2.0 notice.
const char *update_ca_data(size_t *size) {
  *size = sizeof(update_ca_pem);
  return update_ca_pem;
}
