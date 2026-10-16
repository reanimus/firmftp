/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright fincs, devkitPro (Calico reference algorithms, ZPL-2.1).
 * Modified/reimplemented for firmftp 2026-10-06: synchronous bounded polling,
 * cancellation, validated CIS, one-bit clock, identification-only allowlist.
 * Attribution and original license: licenses/calico.txt, docs/M1-SDIO.md.
 */
#include "m1_sdio.h"
#include "m1_tmio_regs.h"
#include <string.h>

typedef struct { const M1Io *io; M1Result *r; uint32_t start, deadline_start,limit_ms; bool serving; } Probe;
static uint16_t rd16(Probe *p, uint16_t off) { return p->io->read16(p->io->ctx,off); }
static uint32_t rd32(Probe *p, uint16_t off) { return p->io->read32(p->io->ctx,off); }
static void wr16(Probe *p, uint16_t off, uint16_t v) { p->io->write16(p->io->ctx,off,v); }
static void wr32(Probe *p, uint16_t off, uint32_t v)
{
    /* Calico tmio_regs.h documents corruption on 32-bit TMIO writes.
       Even logical word registers use two ordered 16-bit writes, low first. */
    wr16(p,off,(uint16_t)v); wr16(p,off+2,(uint16_t)(v>>16));
}
static uint32_t now(Probe *p) { return p->io->ticks(p->io->ctx); }
static bool elapsed(Probe *p, uint32_t start, uint32_t ms)
{ return (uint32_t)(now(p)-start) >= ms*p->io->ticks_per_ms; }
static M1Error check(Probe *p)
{
    if (p->io->service(p->io->ctx)) return M1_CANCELLED;
    return p->limit_ms&&elapsed(p,p->deadline_start,p->limit_ms) ? M1_PROBE_TIMEOUT : M1_OK;
}
static void stage(Probe *p, M1Stage s)
{ p->r->stage=s; p->io->stage(p->io->ctx,s); }
static M1Error delay(Probe *p, uint32_t ms)
{
    uint32_t start=now(p);
    while (!elapsed(p,start,ms)) { M1Error e=check(p); if(e) return e; }
    return check(p);
}
static void snapshot(Probe *p)
{
    /* Known-safe controller status/error/response registers only. No FIFO dump. */
    p->r->last_status=rd32(p,M1_REG_STATUS);
    p->r->last_error_status=rd32(p,M1_REG_ERROR);
    p->r->last_response=rd32(p,M1_REG_RESPONSE);
}
static M1Error wait_status(Probe *p, uint32_t start, uint32_t mask,
                           bool set, M1Error timeout, bool inspect_errors)
{
    for (;;) {
        M1Error e=check(p); if(e) return e;
        uint32_t s=rd32(p,M1_REG_STATUS);
        if(inspect_errors && (s&M1_STAT_ERRORS)) return M1_CONTROLLER_ERROR;
        if(((s&mask)!=0)==set) return M1_OK;
        if(elapsed(p,start,M1_COMMAND_MS)) return timeout;
    }
}

bool m1_cmd52_arg(bool write,unsigned fn,uint32_t addr,uint8_t value,uint32_t *arg)
{
    if(!arg || fn>7 || addr>0x1ffffu || (!write && value)) return false;
    *arg=(write ? UINT32_C(0x80000000):0) | ((uint32_t)fn<<28) | (addr<<9) | value;
    return true;
}
bool m1_cmd53_arg(bool write,unsigned fn,uint32_t addr,bool inc,size_t n,uint32_t *arg)
{
    if(!arg || fn>7 || addr>0x1ffffu || !n || n>512 || (inc && n>0x20000u-addr)) return false;
    *arg=(write ? UINT32_C(0x80000000):0) | ((uint32_t)fn<<28) |
         (inc ? UINT32_C(0x04000000):0) | (addr<<9) | ((uint32_t)n&511u);
    return true; /* Byte mode only. 512 is encoded as zero. */
}

static M1Error transact(Probe *p,uint16_t cmd,uint32_t arg,uint8_t *buf,size_t size)
{
    M1Result *r=p->r;
    uint32_t start=now(p);
    M1Error e=wait_status(p,start,M1_STAT_BUSY,false,M1_BUSY_TIMEOUT,false);
    if(e) { snapshot(p); return e; }
    r->last_command=cmd; r->last_arg=arg;
    /* W0C, never RMW. Keep CMD_BUSY set in acknowledgment writes (donor rule). */
    wr32(p,M1_REG_STATUS,M1_STAT_BUSY);
    wr16(p,M1_REG_STOP,0); /* No automatic CMD12, including CMD53. */
    wr16(p,M1_REG_BLOCKS,1);
    wr16(p,M1_REG_LENGTH,(uint16_t)size);
    wr32(p,M1_REG_ARG,arg);
    ++r->commands;
    wr16(p,M1_REG_CMD,cmd);
    e=wait_status(p,start,M1_STAT_RESPONSE,true,M1_RESPONSE_TIMEOUT,true);
    if(e) goto done;
    r->last_response=rd32(p,M1_REG_RESPONSE);
    if((cmd==M1_CMD52 || cmd==M1_CMD53_READ || cmd==M1_CMD53_WRITE) &&
       (r->last_response&0xcb00u)) { e=M1_CARD_ERROR; goto done; }
    if(cmd==M1_CMD3 && (r->last_response&0xe000u)) { e=M1_CARD_ERROR; goto done; }
    if(cmd==M1_CMD7 && (r->last_response&UINT32_C(0x80c80000))) { e=M1_CARD_ERROR; goto done; }
    if(size) {
        bool read=cmd==M1_CMD53_READ;
        uint32_t bit=read ? M1_STAT_RX:M1_STAT_TX;
        e=wait_status(p,start,bit,true,M1_FIFO_TIMEOUT,true);
        if(e) goto done;
        /* Ack only this FIFO indication before service, preserving DATA_END. */
        wr32(p,M1_REG_STATUS,~bit);
        for(size_t i=0;i<size;i+=2) {
            if(read) {
                uint16_t v=rd16(p,M1_REG_FIFO);
                buf[i]=(uint8_t)v;
                if(i+1<size) buf[i+1]=(uint8_t)(v>>8);
            } else {
                uint16_t v=buf[i];
                if(i+1<size) v|=(uint16_t)buf[i+1]<<8;
                wr16(p,M1_REG_FIFO,v);
            }
        }
        if(read) r->pio_read_bytes+=(uint32_t)size;
        else r->pio_write_bytes+=(uint32_t)size;
        e=wait_status(p,start,M1_STAT_DATA_END,true,M1_DATA_TIMEOUT,true);
        if(e) goto done;
    }
    e=wait_status(p,start,M1_STAT_BUSY,false,M1_BUSY_TIMEOUT,true);
    if(!e && size) ++r->data_commands_ok;
done:
    snapshot(p);
    return e;
}
static M1Error direct(Probe *p,bool write,unsigned fn,uint32_t addr,uint8_t *value)
{
    uint32_t arg;
    if(!m1_cmd52_arg(write,fn,addr,write ? *value:0,&arg)) return M1_BAD_ARGUMENT;
    M1Error e=transact(p,M1_CMD52,arg,NULL,0);
    if(!e) {
        if(write) ++p->r->direct_write_bytes;
        else { *value=(uint8_t)p->r->last_response; ++p->r->direct_read_bytes; }
    }
    return e;
}
static M1Error read_bytes(Probe *p,uint32_t addr,uint8_t *data,size_t n)
{
    if(addr>0x1ffffu || n>0x20000u-addr) return M1_CIS_RANGE;
    for(size_t i=0;i<n;++i) { M1Error e=direct(p,false,0,addr+(uint32_t)i,data+i); if(e) return e; }
    return M1_OK;
}
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)p[1]<<8); }
static uint32_t le24(const uint8_t *p) { return p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16; }

static M1Error read_cis(Probe *p)
{
    M1Result *r=p->r;
    uint32_t addr=r->common_cis,start=addr;
    bool manfid=false,funce=false;
    if(addr<0x1000u || addr>0x1ffffu) return M1_CIS_RANGE;
    for(unsigned tuples=0;tuples<M1_CIS_TUPLES;++tuples) {
        if(addr-start>=M1_CIS_BYTES) return M1_CIS_LIMIT;
        uint8_t id,len,data[4];
        r->cis_tuple_address=addr;
        r->cis_tuple_id_valid=r->cis_tuple_length_valid=false;
        r->cis_tuple_id=r->cis_tuple_length=0;
        M1Error e=read_bytes(p,addr++,&id,1); if(e) return e;
        r->cis_tuple_id=id; r->cis_tuple_id_valid=true; ++r->cis_tuple_count;
        if(id==0xff) return manfid ? M1_OK:M1_NO_MANFID;
        if(id==0) continue; /* NULL is one byte, END has no length byte. */
        if(addr-start>=M1_CIS_BYTES) return M1_CIS_LIMIT;
        e=read_bytes(p,addr++,&len,1); if(e) return e;
        r->cis_tuple_length=len; r->cis_tuple_length_valid=true;
        /* A 0xff link also ends the chain (pinned Linux sdio_read_cis).
           Empty unhandled tuples are legal to skip, as in pinned Calico.
           Both header bytes were consumed, so len=0 still makes progress.
           Required MANFID/FUNCE data retains its minimum-length check below. */
        if(len==0xff) return manfid ? M1_OK:M1_NO_MANFID;
        if(!len) {
            if(!r->cis_empty_tuples) {
                r->cis_first_empty_address=r->cis_tuple_address;
                r->cis_first_empty_id=id;
            }
            ++r->cis_empty_tuples;
        }
        if(addr>0x20000u || len>0x20000u-addr) return M1_CIS_RANGE;
        if(addr-start>M1_CIS_BYTES || len>M1_CIS_BYTES-(addr-start)) return M1_CIS_LIMIT;
        if(id==0x20 || id==0x22) {
            if(len<4 || (id==0x20 ? manfid:funce)) return M1_CIS_FORMAT;
            e=read_bytes(p,addr,data,4); if(e) return e;
            if(id==0x20) { p->r->vendor=le16(data); p->r->device=le16(data+2); manfid=true; }
            else {
                if(data[0]!=0) return M1_CIS_FORMAT;
                p->r->function0_max_block=le16(data+1); funce=true;
                /* Calico tmioDecodeTranSpeed: SD TRAN_SPEED unit/multiplier.
                 * Reserved bit/unit and zero multiplier are unsupported. */
                static const uint16_t units[]={10,100,1000,10000};
                static const uint8_t mult[]={0,10,12,13,15,20,25,30,35,40,45,50,55,60,70,80};
                r->cis_speed=data[3];
                if(!(data[3]&0x80) && (data[3]&7)<4)
                    r->cis_max_hz=1000u*units[data[3]&7]*mult[(data[3]>>3)&15];
            }
        }
        addr+=len;
    }
    return M1_CIS_LIMIT;
}

static M1Error identify(Probe *p)
{
    M1Result *r=p->r;
    stage(p,M1_STAGE_IDLE);
    M1Error e=transact(p,M1_CMD0,0,NULL,0); if(e) return e;
    stage(p,M1_STAGE_OCR);
    e=transact(p,M1_CMD5,0,NULL,0); if(e) return e;
    r->ocr=r->last_response;
    if(!(r->ocr&(1u<<20))) return M1_BAD_OCR;
    uint32_t start=now(p);
    for(unsigned tries=0;;++tries) {
        e=transact(p,M1_CMD5,1u<<20,NULL,0); if(e) return e;
        r->ocr=r->last_response;
        if(r->ocr&(1u<<31)) break;
        if(tries>=99 || elapsed(p,start,1000)) return M1_OCR_TIMEOUT;
        e=delay(p,10); if(e) return e;
    }
    r->num_functions=(r->ocr>>28)&7u;
    if(!r->num_functions || !(r->ocr&(1u<<20)) || (r->ocr&(1u<<27))) return M1_BAD_OCR;
    stage(p,M1_STAGE_RCA);
    e=transact(p,M1_CMD3,0,NULL,0); if(e) return e;
    r->rca=r->last_response>>16;
    if(!r->rca) return M1_BAD_RCA;
    stage(p,M1_STAGE_SELECT);
    e=transact(p,M1_CMD7,(uint32_t)r->rca<<16,NULL,0); if(e) return e;
    stage(p,M1_STAGE_CCCR);
    uint8_t cccr[9]={0};
    e=read_bytes(p,0,cccr,5); if(e) return e;
    /* Do not read the write-only abort register at 0x06. */
    e=read_bytes(p,7,cccr+7,2); if(e) return e;
    r->revision=cccr[0]; r->sd_revision=cccr[1]; r->io_enable=cccr[2];
    r->io_ready=cccr[3]; r->irq_enable=cccr[4];
    r->bus_interface=cccr[7]; r->capabilities=cccr[8];
    /* Cold reset is a hypothesis tested by this readback, not a loader assumption. */
    if(r->io_enable || r->irq_enable || (r->bus_interface&3u)) return M1_NOT_RESET;
    uint8_t b[3];
    e=read_bytes(p,9,b,3); if(e) return e;
    r->common_cis=le24(b);
    stage(p,M1_STAGE_CIS);
    e=read_cis(p); if(e) return e;
    stage(p,M1_STAGE_FBR);
    for(unsigned i=0;i<r->num_functions;++i) {
        uint32_t base=(i+1u)*0x100u;
        M1Function *f=&r->functions[i];
        e=read_bytes(p,base,b,2); if(e) return e;
        f->interface_code=b[0]&15u; f->extended_interface=b[1];
        e=read_bytes(p,base+9,b,3); if(e) return e;
        f->cis=le24(b);
        if(f->cis<0x1000u || f->cis>0x1ffffu) return M1_CIS_RANGE;
        e=read_bytes(p,base+0x10,b,2); if(e) return e;
        f->block_size=le16(b);
    }
    r->identity_valid=true;
    /* Only these donor-supported families have the reviewed diagnostic window.
       Unsupported identities stop before enabling a function or writing it. */
    if(r->vendor!=0x0271 || (r->device!=0x0200 && r->device!=0x0201) || r->num_functions!=1)
        return M1_UNSUPPORTED_CARD;
    stage(p,M1_STAGE_FUNCTION);
    uint8_t enable=2;
    e=direct(p,true,0,2,&enable); if(e) return e;
    start=now(p);
    for(unsigned tries=0;;++tries) {
        e=direct(p,false,0,3,&r->io_ready); if(e) return e;
        if(r->io_ready&2u) break;
        if(tries>=99 || elapsed(p,start,1000)) return M1_FUNCTION_TIMEOUT;
        e=delay(p,10); if(e) return e;
    }
    e=direct(p,false,0,2,&r->io_enable); if(e) return e;
    if(r->io_enable!=2) return M1_NOT_RESET;
    stage(p,M1_STAGE_CHIP);
    /* Calico ar6kDevReadRegDiag: set upper address bytes, trigger read with
       LSB last, read window data. Fixed target CHIP_ID register 0x000040ec.
       This writes only the volatile READ-address window, never target memory. */
    uint8_t upper[3]={0x40,0,0},lower[1]={0xec},chip[4]={0};
    uint32_t arg;
    if(!m1_cmd53_arg(true,1,0x47d,true,3,&arg)) return M1_BAD_ARGUMENT;
    e=transact(p,M1_CMD53_WRITE,arg,upper,3); if(e) return e;
    if(!m1_cmd53_arg(true,1,0x47c,true,1,&arg)) return M1_BAD_ARGUMENT;
    e=transact(p,M1_CMD53_WRITE,arg,lower,1); if(e) return e;
    if(!m1_cmd53_arg(false,1,0x474,true,4,&arg)) return M1_BAD_ARGUMENT;
    e=transact(p,M1_CMD53_READ,arg,chip,4); if(e) return e;
    r->chip_id=le24(chip) | (uint32_t)chip[3]<<24;
    if(r->chip_id==0 || r->chip_id==UINT32_MAX) return M1_BAD_CHIP_ID;
    r->chip_id_valid=true; /* An observation, not a firmware/profile match. */
    return M1_OK;
}

static M1Error link_transfer(void *ctx,bool write,uint32_t address,uint8_t *buf,size_t n)
{
    Probe *p=ctx; uint32_t arg;
    if(!buf || !m1_cmd53_arg(write,1,address,true,n,&arg)) return M1_BAD_ARGUMENT;
    M1Error e=transact(p,write ? M1_CMD53_WRITE:M1_CMD53_READ,arg,buf,n);
    if(e) p->r->error=e;
    return e;
}
static M1Error link_direct(void *ctx,bool write,uint32_t address,uint8_t *value)
{
    Probe *p=ctx;
    if(!value) return M1_BAD_ARGUMENT;
    M1Error e=direct(p,write,0,address,value);
    if(e) p->r->error=e;
    return e;
}
static uint32_t link_ticks(void *ctx) { return now(ctx); }
static bool link_cancel(void *ctx)
{
    Probe *p=ctx; M1Error e=check(p);
    if(e) p->r->error=e;
    return e!=M1_OK;
}
static M1Error link_data_clock(void *ctx)
{
    Probe *p=ctx; M1Result *r=p->r;
    if(r->data_clock_verified || r->data_clock_reg) return M1_BAD_ARGUMENT;
    stage(p,M1_STAGE_DATA_CLOCK);
    M1Error e=check(p);
    if(e) goto failed;
    /* No arbitrary frequency setter. Full profile is validated by M2 before
     * this callback; independently gate the physical identity and CIS here. */
    if(!r->identity_valid || !r->chip_id_valid || r->vendor!=0x271 ||
       r->device!=0x201 || r->chip_id!=0x0d000001 || (r->capabilities&0x40) ||
       r->cis_max_hz<M1_CLOCK_HZ/16u) { e=M1_CLOCK_UNSUPPORTED; goto failed; }
    e=wait_status(p,now(p),M1_STAT_BUSY,false,M1_BUSY_TIMEOUT,true);
    if(e) goto failed;
    /* Calico tmio.c: disable old clock, replace divider, enable new clock.
     * We own all clock bits and leave power-save/high-speed/width unchanged. */
    wr16(p,M1_REG_CLOCK,M1_CLOCK_DIV256);
    wr16(p,M1_REG_CLOCK,M1_CLOCK_DIV16);
    wr16(p,M1_REG_CLOCK,M1_CLOCK_DIV16|M1_CLOCK_ENABLE);
    r->data_clock_reg=rd16(p,M1_REG_CLOCK);
    r->data_clock_hz=M1_CLOCK_HZ/16u;
    if(r->data_clock_reg!=(M1_CLOCK_DIV16|M1_CLOCK_ENABLE)) { e=M1_CLOCK_VERIFY; goto failed; }
    uint8_t enable=0,ready=0;
    e=direct(p,false,0,2,&enable); if(e) goto failed;
    e=direct(p,false,0,3,&ready); if(e) goto failed;
    if(enable!=2 || ready!=2) { e=M1_CLOCK_VERIFY; goto failed; }
    r->data_clock_verified=true;
    stage(p,M1_STAGE_DONE);
    return M1_OK;
failed:
    snapshot(p);r->error=e;return e; /* Session owner resets radio/controller. */
}
static M1Error link_data_width(void *ctx)
{
    Probe *p=ctx; M1Result *r=p->r;
    if(r->data_width_attempted) return M1_BAD_ARGUMENT;
    r->data_width_attempted=true;stage(p,M1_STAGE_DATA_WIDTH);
    M1Error e=check(p);if(e) goto failed;
    if(!r->data_clock_verified || r->vendor!=0x271 || r->device!=0x201 ||
       r->chip_id!=0x0d000001) {e=M1_WIDTH_UNSUPPORTED;goto failed;}
    uint8_t bus,caps,irq,value;
    e=direct(p,false,0,7,&bus);if(e) goto failed;
    e=direct(p,false,0,8,&caps);if(e) goto failed;
    e=direct(p,false,0,4,&irq);if(e) goto failed;
    r->width_bus_before=bus;r->width_caps_before=caps;
    /* Calico sdio.c: normal-speed cards support four-bit; low-speed requires
     * 4BLS. This profile remains normal-speed only. Polling keeps IRQs off. */
    if((caps&0x40) || (bus&3)!=0 || irq) {e=M1_WIDTH_UNSUPPORTED;goto failed;}
    /* E4MI bit5 enables unsupported four-bit block-gap interrupts. Preserve
     * all other CCCR capabilities and interface bits, including card pull-up. */
    value=(uint8_t)(caps&~0x20u);
    if(value!=caps) {e=direct(p,true,0,8,&value);if(e) goto failed;}
    e=direct(p,false,0,8,&r->width_caps_after);if(e) goto failed;
    if(r->width_caps_after!=value) {e=M1_WIDTH_VERIFY;goto failed;}
    value=(uint8_t)((bus&~3u)|2u);
    e=direct(p,true,0,7,&value);if(e) goto failed;
    /* CMD52 uses the command line, independent of DAT bus width. No CMD53
     * is allowed between the card write and successful host-width change. */
    e=direct(p,false,0,7,&r->width_bus_after);if(e) goto failed;
    if(r->width_bus_after!=value) {e=M1_WIDTH_VERIFY;goto failed;}
    e=wait_status(p,now(p),M1_STAT_BUSY,false,M1_BUSY_TIMEOUT,true);if(e) goto failed;
    uint16_t option=rd16(p,M1_REG_OPTION);
    if(!(option&M1_OPTION_WIDTH1)) {e=M1_WIDTH_VERIFY;goto failed;}
    wr16(p,M1_REG_OPTION,(uint16_t)(option&~M1_OPTION_WIDTH1));
    r->data_option=rd16(p,M1_REG_OPTION);
    if(r->data_option!=(uint16_t)(option&~M1_OPTION_WIDTH1)) {e=M1_WIDTH_VERIFY;goto failed;}
    r->data_bus_width=4;r->data_width_verified=true;stage(p,M1_STAGE_DONE);
    return M1_OK;
failed:
    snapshot(p);r->error=e;return e; /* No retries/fallback with partial switch. */
}
static bool link_begin_service(void *ctx,uint32_t ms)
{
    Probe *p=ctx;
    if(ms>M1_SERVICE_MAX_MS || p->serving || p->r->stage!=M1_STAGE_DONE ||
       !p->r->identity_valid || !p->r->chip_id_valid || check(p)!=M1_OK ||
       p->io->ticks_per_ms>UINT32_MAX/(2u*M1_SERVICE_MAX_MS)) return false;
    p->deadline_start=now(p); p->limit_ms=ms; p->serving=true; return true;
}
M1Error m1_probe(const M1Io *io,M1Result *r) { return m1_session(io,r,NULL,NULL); }
M1Error m1_session(const M1Io *io,M1Result *r,M1Continuation run,void *ctx)
{
    if(!r) return M1_BAD_INTERFACE;
    memset(r,0,sizeof(*r));
    if(!io || !io->read16 || !io->read32 || !io->write16 ||
       !io->ticks || !io->service || !io->stage || !io->reset || !io->select_atheros ||
       !io->ticks_per_ms || io->ticks_per_ms>UINT32_MAX/(2u*60000u))
        return r->error=M1_BAD_INTERFACE;
    uint32_t start=io->ticks(io->ctx);
    Probe p={io,r,start,start,M1_PROBE_MS,false};
    r->data_bus_width=1;
    stage(&p,M1_STAGE_HOST);
    r->controller_ports=rd16(&p,M1_REG_PORT);
    r->controller_revision=rd16(&p,M1_REG_REVISION);
    if(r->controller_ports==0xffff || !(r->controller_ports&0x700u))
        return r->error=M1_NO_CONTROLLER;
    stage(&p,M1_STAGE_RESET);
    io->reset(io->ctx,true);
    io->select_atheros(io->ctx);
    wr32(&p,M1_REG_MASK,UINT32_MAX);
    wr16(&p,M1_REG_SDIO_MODE,0);
    wr16(&p,M1_REG_SDIO_MASK,UINT16_MAX);
    wr16(&p,M1_REG_EXT_SDIO,0x700);
    wr16(&p,M1_REG_CLOCK,0);
    r->error=delay(&p,100); if(r->error) goto stop;
    /* Reset ONLY physical TMIO2. No call to the donor's all-controller init. */
    wr16(&p,M1_REG_RESET,0); wr16(&p,M1_REG_RESET,1);
    wr16(&p,M1_REG_FIFO32,0); wr16(&p,M1_REG_DMA,0);
    wr16(&p,M1_REG_LENGTH32,0); wr16(&p,M1_REG_BLOCKS32,0);
    wr16(&p,M1_REG_PORT,0);
    wr16(&p,M1_REG_STOP,0);
    wr16(&p,M1_REG_OPTION,0xc0e9); /* 1-bit, no-C2; timeout field 14, detect field 9. */
    wr16(&p,M1_REG_EXT_MASK,UINT16_MAX);
    wr16(&p,M1_REG_EXT_DAT3_MASK,UINT16_MAX);
    wr32(&p,M1_REG_STATUS,M1_STAT_BUSY);
    io->reset(io->ctx,false);
    r->error=delay(&p,50); if(r->error) goto stop;
    wr16(&p,M1_REG_CLOCK,M1_CLOCK_DIV256);
    wr16(&p,M1_REG_CLOCK,M1_CLOCK_DIV256|M1_CLOCK_ENABLE);
    r->error=delay(&p,1); if(r->error) goto stop;
    r->error=identify(&p);
    if(!r->error && run) {
        stage(&p,M1_STAGE_DONE);
        p.limit_ms=60000;
        const M1Link link={&p,link_transfer,link_direct,link_ticks,link_cancel,io->ticks_per_ms,link_begin_service,link_data_clock,link_data_width};
        run(&link,r,ctx);
    }
stop:
    /* One attempt per call. Higher-level recovery may re-enter only
       after this full quiesce. Stop without CMD12, speculative
       target reset commands, pending interrupts, or touching the SD controller. */
    io->reset(io->ctx,true);
    wr16(&p,M1_REG_CLOCK,0);
    wr32(&p,M1_REG_MASK,UINT32_MAX);
    wr16(&p,M1_REG_SDIO_MASK,UINT16_MAX);
    wr16(&p,M1_REG_RESET,0); wr16(&p,M1_REG_RESET,1);
    r->quiesced=true;
    r->elapsed_ticks=now(&p)-p.start;
    if(!r->error && !run) stage(&p,M1_STAGE_DONE);
    return r->error;
}
const char *m1_error_name(M1Error e)
{
    static const char *const names[]={"OK","BAD_INTERFACE","UNSUPPORTED_MODEL","NO_CONTROLLER",
        "CANCELLED","PROBE_TIMEOUT","BUSY_TIMEOUT","RESPONSE_TIMEOUT","CONTROLLER_ERROR",
        "CARD_ERROR","OCR_TIMEOUT","BAD_OCR","BAD_RCA","NOT_RESET","CIS_RANGE",
        "CIS_FORMAT","CIS_LIMIT","NO_MANFID","UNSUPPORTED_CARD","FUNCTION_TIMEOUT",
        "FIFO_TIMEOUT","DATA_TIMEOUT","BAD_CHIP_ID","BAD_ARGUMENT","CLOCK_UNSUPPORTED","CLOCK_VERIFY","WIDTH_UNSUPPORTED","WIDTH_VERIFY"};
    return (unsigned)e<sizeof(names)/sizeof(names[0]) ? names[e]:"UNKNOWN_ERROR";
}
const char *m1_stage_name(M1Stage s)
{
    static const char *const names[]={"RADIO HOST","RADIO RESET","SDIO CMD0","SDIO OCR",
        "SDIO RCA","SDIO SELECT","SDIO CCCR","SDIO CIS","SDIO FBR","SDIO FUNCTION",
        "RADIO CHIP ID","RADIO ID OK","SDIO DATA CLOCK","SDIO 4-BIT"};
    return (unsigned)s<sizeof(names)/sizeof(names[0]) ? names[s]:"UNKNOWN_STAGE";
}
