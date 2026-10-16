/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "m3_preflight.h"
#define RECOVERY_RECORDS 16u
/* No service/outage lifetime cap. Attempts remain individually bounded and
 * cancellable; the caller must drain all owners before retrying. */
typedef enum { RECOVERY_STOP,RECOVERY_RESCAN,RECOVERY_RESTART } RecoveryAction;
typedef struct { RecoveryAction action;uint32_t wait_ms; } RecoveryStep;
typedef struct { uint64_t retries,restarts;unsigned backoff; } Recovery;
void recovery_online(Recovery *);
RecoveryStep recovery_next(Recovery *,M2Error,M3Error,M2Error transport,bool clean);
