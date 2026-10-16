/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "types.h"
#include "fs.h"
#include "m0_platform.h"
#include "m3_auth.h"
#include "m3_credentials.h"
#include "drivers/pxi.h"
#include "drivers/cache.h"
#include "ipc_handler.h"
#include <string.h>

/* Static cache-line-separated PXI buffers; one synchronous ARM11 caller. */
static alignas(32) uint32_t random_word[8];
typedef struct { bool (*cancel)(void); } Context;
static uint32_t ticks(void *ctx) { (void)ctx; return m0_ticks(); }
static bool cancelled(void *ctx) { Context *c=ctx; return c->cancel && c->cancel(); }
static bool read_random(void *ctx,unsigned lane,uint32_t *out)
{
    (void)ctx;
    if(lane>1) return false;
    /* Existing ARM9 getters read only 10011000/10011010. PXI handles both
     * caches and has independent bounded waits with a terminal fault on loss.
     * Dedicated full cache line avoids sharing private caller stack contents. */
    memset(random_word,0,sizeof(random_word));
    const u32 command[]={ (u32)random_word,sizeof(random_word) };
    u32 result=PXI_sendCmd(lane ? IPC_CMD9_PRNG_GET_RAND1:IPC_CMD9_PRNG_GET_RAND0,command,2);
    if(!result) *out=random_word[0];
    m3_secret_clear(random_word,sizeof(random_word));
    cleanDCacheRange(random_word,sizeof(random_word));
    return result==0;
}
M3CredentialError m3_load_credentials_native(const M2Config *config,const uint8_t *psk,size_t pn,
                                            const uint8_t *pmk,M3AuthMaterial *out,
                                            M3CredentialResult *r,bool (*cancel)(void))
{
    Context c={cancel};
    const M3NonceIo io={&c,NULL,ticks,cancelled,m0_ticks_per_ms()};
    const M3EntropyIo entropy_io={&c,read_random,ticks,cancelled,m0_ticks_per_ms()};
    return m3_inline_credentials(config,psk,pn,pmk,&io,&entropy_io,out,r);
}
