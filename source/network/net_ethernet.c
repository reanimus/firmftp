/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "net_ip.h"
#include <string.h>
static const uint8_t snap[6]={0xaa,0xaa,3,0,0,0};
NetFrameCheck net_nwm_frame(const uint8_t *p,size_t n,NetFrameInfo *f)
{
    if(!f) return NET_FRAME_ARGUMENT;
    memset(f,0,sizeof(*f));
    if(!p) return f->check=NET_FRAME_ARGUMENT;
    if(n<19) return f->check=NET_FRAME_SIZE;
    if(n>NET_NWM_MAX) {
        /* Preserve public size evidence even when an envelope is too large. */
        f->declared=(uint16_t)((uint16_t)p[14]<<8|p[15]);
        f->available=n-16>UINT16_MAX ? UINT16_MAX:(uint16_t)(n-16);
        f->length_present=true;return f->check=NET_FRAME_SIZE;
    }
    if(p[1]&0xc3) return f->check=NET_FRAME_HEADER;
    f->declared=(uint16_t)((uint16_t)p[14]<<8|p[15]);
    f->available=(uint16_t)(n-16); f->length_present=true;
    if(f->declared<3 || f->declared>NET_IP_MTU+8u) return f->check=NET_FRAME_LENGTH;
    if(f->declared>f->available) return f->check=NET_FRAME_TRUNCATED;
    f->llc_snap=memcmp(p+16,snap,3)==0;
    if(f->llc_snap && f->declared<8) return f->check=NET_FRAME_LENGTH;
    if(f->declared!=f->available) {
        /* RFC1042 frame/MAC discussion: padding meets Ethernet minimum size,
         * outside the declared data. 64 with FCS means 60 without, + NWM2.
         * Host-tested support; M3-004's hardware failure was instead SNAP. */
        if(n!=62 || f->declared>=46) return f->check=NET_FRAME_EXTENT;
        f->padding=(uint8_t)(f->available-f->declared);
        for(size_t at=16+f->declared;at<n;++at)
            if(p[at]) return f->check=NET_FRAME_PADDING;
    }
    /* Envelope bounds precede protocol dispatch. RFC1042 identifies our
     * protocol by LLC AA/AA/03 + OUI000000; other LLC/OUI is not IP/EAPOL.
     * M3-004 proved a SNAP mismatch, not a particular unrelated protocol. */
    if(!f->llc_snap) return f->check=NET_FRAME_SNAP;
    if(memcmp(p+19,snap+3,3)) return f->check=NET_FRAME_SNAP;
    f->snap_valid=true; f->ethertype=(uint16_t)((uint16_t)p[22]<<8|p[23]);
    return f->check=NET_FRAME_OK;
}
const char *net_frame_check_name(NetFrameCheck check)
{
    static const char *const names[]={"OK","ARGUMENT","SIZE","HEADER","LENGTH","TRUNCATED","SNAP","EXTENT","PADDING"};
    return (unsigned)check<sizeof(names)/sizeof(*names) ? names[check]:"UNKNOWN";
}
bool net_eth_to_nwm(const uint8_t *p,size_t n,uint8_t *out,size_t *size)
{
    if(!size) return false;
    size_t cap=*size; *size=0;
    if(!p || !out || n<14 || n>NET_ETH_MAX || cap<n+10 ||
       !(p[12]==8 && (p[13]==0 || p[13]==6))) return false;
    out[0]=out[1]=0; memcpy(out+2,p,12);
    size_t length=n-14+8; out[14]=(uint8_t)(length>>8); out[15]=(uint8_t)length;
    memcpy(out+16,snap,6); memcpy(out+22,p+12,n-12); *size=n+10; return true;
}
bool net_nwm_to_eth(const uint8_t *p,size_t n,uint8_t *out,size_t *size)
{
    if(!size) return false;
    size_t cap=*size; *size=0;
    NetFrameInfo f;
    if(!out || net_nwm_frame(p,n,&f) || cap<(size_t)f.declared+6 ||
       !(f.ethertype==0x800 || f.ethertype==0x806)) return false;
    memcpy(out,p+2,12); memcpy(out+12,p+22,f.declared-6u);
    *size=f.declared+6u; return true; /* Padding never enters lwIP. */
}
