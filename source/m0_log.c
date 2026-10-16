/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "m0_log.h"
uint32_t m0_complete_log(const M0LogIo *io, const void *data, uint32_t size)
{
    uint32_t written=0;
    uint32_t res=size>M0_LOG_MAX ? M0_LOG_SHORT_WRITE : io->write(io->ctx,data,size,&written);
    if(!res && written!=size) res=M0_LOG_SHORT_WRITE;
    if(!res) res=io->sync(io->ctx);
    uint32_t closed=io->close(io->ctx);
    return res ? res : closed;
}
