/*
 *   This file is part of open_agb_firm
 *   Copyright (C) 2023 derrek, profi200
 *
 *   This program is free software: you can redistribute it and/or modify
 *   it under the terms of the GNU General Public License as published by
 *   the Free Software Foundation, either version 3 of the License, or
 *   (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *   GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *   along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "m0_platform.h"
#include "types.h"
#include "drivers/pxi.h"
#ifdef __ARM9__
#include "arm9/drivers/interrupt.h"
#elif __ARM11__
#include "arm11/drivers/interrupt.h"
#endif // #ifdef __ARM9__
#include "debug.h"
#include "ipc_handler.h"
#include "fb_assert.h"
#include "drivers/cache.h"


static vu32 g_lastResp[2] = {0};
static volatile bool m0_pxi_error;
#ifdef __ARM9__
static volatile bool m0_pending;
static volatile bool m0_power_pending;
static u32 m0_cmd, m0_buf[IPC_MAX_PARAMS];
#endif



static void pxiIrqHandler(UNUSED u32 id);

static inline void sendWord(Pxi *const pxi, u32 word)
{
	M0_WAIT_WHILE(pxi->cnt & PXI_CNT_SEND_FULL, 100, "PXI_SEND");
	pxi->send = word;
}

static inline u32 recvWord(const Pxi *const pxi)
{
	M0_WAIT_WHILE(pxi->cnt & PXI_CNT_RECV_EMPTY, 10000, "PXI_RECV");
	return pxi->recv;
}

static inline bool getFifoError(const Pxi *const pxi)
{
	return !!(pxi->cnt & PXI_CNT_FIFO_ERROR);
}

static inline void sendSyncRequest(Pxi *const pxi)
{
	pxi->sync_irq = PXI_SYNC_IRQ_IRQ_EN | PXI_SYNC_IRQ_IRQ;
}

void PXI_init(void)
{
	Pxi *const pxi = getPxiRegs();
	pxi->sync = PXI_SYNC_IRQ_EN;
	pxi->cnt  = PXI_CNT_EN_FIFOS | PXI_CNT_FIFO_ERROR | PXI_CNT_FLUSH_SEND;

	// TODO: Make this handshake IRQ driven.
#ifdef __ARM9__
	sendWord(pxi, 0x99);
	if(recvWord(pxi) != 0x11) m0_fault("PXI_HANDSHAKE9");

	IRQ_registerIsr(IRQ_PXI_SYNC, pxiIrqHandler);
#elif __ARM11__
	if(recvWord(pxi) != 0x99) m0_fault("PXI_HANDSHAKE11");
	sendWord(pxi, 0x11);

	IRQ_registerIsr(IRQ_PXI_SYNC, 13, 0, pxiIrqHandler);
#endif // #ifdef __ARM9__
}

void PXI_deinit(void)
{
	Pxi *const pxi = getPxiRegs();
	pxi->cnt  = PXI_CNT_FIFO_ERROR | PXI_CNT_FLUSH_SEND;
	pxi->sync = 0;
}

static void pxiIrqHandler(UNUSED u32 id)
{
	Pxi *const pxi = getPxiRegs();
	if(pxi->cnt & PXI_CNT_RECV_EMPTY) { m0_pxi_error = true; return; }
	const u32 cmdCode = pxi->recv;
	if(cmdCode & IPC_CMD_RESP_FLAG)
	{
		g_lastResp[0] = cmdCode;
		if(pxi->cnt & PXI_CNT_RECV_EMPTY) { m0_pxi_error = true; return; }
		g_lastResp[1] = pxi->recv;
		return;
	}

	const u32 sendBufs = IPC_CMD_SEND_BUFS_MASK(cmdCode);
	const u32 recvBufs = IPC_CMD_RECV_BUFS_MASK(cmdCode);
	const u32 params   = IPC_CMD_PARAMS_MASK(cmdCode);
	const u32 words    = (sendBufs * 2) + (recvBufs * 2) + params;
	if(words > IPC_MAX_PARAMS || words > 14) { m0_pxi_error = true; return; }

	u32 buf[IPC_MAX_PARAMS];
	for(u32 i = 0; i < words; i++) {
        if(pxi->cnt & PXI_CNT_RECV_EMPTY) { m0_pxi_error = true; return; }
        buf[i] = pxi->recv;
    }
	if(getFifoError(pxi)) { m0_pxi_error = true; return; }

#ifdef __ARM9__
    /* A fatal ARM11 request may interrupt an existing filesystem command.
     * Queue cleanup separately, then execute it after that command returns.
     * Never re-enter FatFs from this ISR. */
    if(cmdCode == IPC_CMD9_PREPARE_POWER) {
        m0_power_pending = true;
        return;
    }
    if(m0_pending) { m0_pxi_error = true; return; }
    for(u32 i = 0; i < words; ++i) m0_buf[i] = buf[i];
    m0_cmd = cmdCode;
    atomic_signal_fence(memory_order_seq_cst); // Same CPU ISR/main ownership, not inter-CPU coherency.
    m0_pending = true;
    return;
#else
    const u32 res = IPC_handleCmd(IPC_CMD_ID_MASK(cmdCode), sendBufs, recvBufs, buf);
	sendWord(pxi, IPC_CMD_RESP_FLAG | cmdCode);
	sendWord(pxi, res);
	sendSyncRequest(pxi);
#endif
}

#ifdef __ARM9__
void m0_pxi_service(void)
{
    if(m0_pxi_error) m0_fault("PXI_PROTOCOL");
    if(!m0_pending && !m0_power_pending) return;
    atomic_signal_fence(memory_order_seq_cst); // Same CPU ISR/main ownership, not inter-CPU coherency.
    const bool power = !m0_pending;
    const u32 cmd = power ? IPC_CMD9_PREPARE_POWER : m0_cmd;
    const u32 res = IPC_handleCmd(IPC_CMD_ID_MASK(cmd), IPC_CMD_SEND_BUFS_MASK(cmd),
                                 IPC_CMD_RECV_BUFS_MASK(cmd), m0_buf);
    Pxi *const pxi = getPxiRegs();
    if(power) m0_power_pending = false;
    else m0_pending = false;
    sendWord(pxi, IPC_CMD_RESP_FLAG | cmd);
    sendWord(pxi, res);
    sendSyncRequest(pxi);
}
#endif

/* One app-context transaction; descriptors retained until response/cache acquire.
 * ARM9 still owns execution. Polling lets ARM11 service networking during SD I/O. */
static bool transaction_active;
static u32 transaction_cmd, transaction_start, transaction_buf[14];
bool PXI_beginCmd(u32 cmd, const u32 *buf, u32 words)

{
    if(transaction_active) return false;
    if(words>14 || words!=2*(IPC_CMD_SEND_BUFS_MASK(cmd)+IPC_CMD_RECV_BUFS_MASK(cmd))+IPC_CMD_PARAMS_MASK(cmd)) m0_fault("PXI_REQUEST_SIZE");
    for(u32 i=0;i<words;++i) transaction_buf[i]=buf[i];
    transaction_cmd=cmd; transaction_start=m0_ticks(); transaction_active=true;
	fb_assert(words <= IPC_MAX_PARAMS);

	const u32 sendBufs = IPC_CMD_SEND_BUFS_MASK(cmd);
	const u32 recvBufs = IPC_CMD_RECV_BUFS_MASK(cmd);
	for(u32 i = 0; i < sendBufs; i++)
	{
		const IpcBuffer *const sendBuf = (IpcBuffer*)&buf[i * sizeof(IpcBuffer) / 4];
		if(sendBuf->ptr && sendBuf->size) cleanDCacheRange(sendBuf->ptr, sendBuf->size);
	}
	// Edge case:
	// memset() 256 bytes string buffer, fRead() 256 bytes from 10 bytes file and fWrite() them to another
	// file. The buffer will be filled with garbage where it wasn't overwritten because of the invalidate.
	// TODO: Should we flush here instead?
	for(u32 i = sendBufs; i < sendBufs + recvBufs; i++)
	{
		const IpcBuffer *const recvBuf = (IpcBuffer*)&buf[i * sizeof(IpcBuffer) / 4];
		if(recvBuf->ptr && recvBuf->size) flushDCacheRange(recvBuf->ptr, recvBuf->size);
	}

	Pxi *const pxi = getPxiRegs();
	if(words > 14) m0_fault("PXI_REQUEST_SIZE");
	sendWord(pxi, cmd);
	for(u32 i = 0; i < words; i++) sendWord(pxi, buf[i]);
	sendSyncRequest(pxi);
	if(getFifoError(pxi)) panic();

    return true;
}
bool PXI_pollCmd(u32 *result)
{
    if(!transaction_active || !result) m0_fault("PXI_NO_TRANSACTION");
    if(m0_pxi_error) m0_fault("PXI_PROTOCOL");
    if(g_lastResp[0] != (IPC_CMD_RESP_FLAG | transaction_cmd)) {
        if((u32)(m0_ticks()-transaction_start)>=5000u*m0_ticks_per_ms()) m0_fault("PXI_RESPONSE");
        return false;
    }
#ifdef __ARM11__
    const u32 sendBufs=IPC_CMD_SEND_BUFS_MASK(transaction_cmd), recvBufs=IPC_CMD_RECV_BUFS_MASK(transaction_cmd);
    const u32 *buf=transaction_buf;
#endif
    g_lastResp[0]=0; *result=g_lastResp[1];

#ifdef __ARM11__
	// The CPU may do speculative prefetches of data after the first invalidation
	// so we need to do it again.
	for(u32 i = sendBufs; i < sendBufs + recvBufs; i++)
	{
		const IpcBuffer *const recvBuf = (IpcBuffer*)&buf[i * sizeof(IpcBuffer) / 4];
		if(recvBuf->ptr && recvBuf->size) invalidateDCacheRange(recvBuf->ptr, recvBuf->size);
	}
#endif // #ifdef __ARM11__

    transaction_active=false;
    return true;
}
u32 PXI_sendCmd(u32 cmd,const u32 *buf,u32 words)
{
    if(!PXI_beginCmd(cmd,buf,words)) m0_fault("PXI_BUSY");
    u32 result;while(!PXI_pollCmd(&result)) { /* Independent timer checked by poll. */ }
    return result;
}
