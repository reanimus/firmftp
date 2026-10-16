/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
/* Synthetic RFC 5737 network. No captures, real addresses or credentials. */
static const uint8_t ipt_server_mac[6]={2,20,21,22,23,24};
static const uint8_t ipt_server[4]={192,0,2,1},ipt_lease[4]={192,0,2,42};
static inline void ipt_be16(uint8_t *p,unsigned v) { p[0]=(uint8_t)(v>>8); p[1]=(uint8_t)v; }
static inline uint16_t ipt_sum(const uint8_t *p,size_t n)
{
    uint32_t s=0;
    while(n>=2) { s+=((unsigned)p[0]<<8)|p[1]; p+=2; n-=2; }
    if(n) s+=(unsigned)p[0]<<8;
    while(s>>16) s=(s&65535)+(s>>16);
    return (uint16_t)~s;
}
static inline unsigned ipt_dhcp_type(const uint8_t *p,size_t n)
{
    if(n<282 || p[12]!=8 || p[13] || p[14]!=0x45 || p[23]!=17 ||
       p[34] || p[35]!=68 || p[36] || p[37]!=67 || p[42]!=1 ||
       memcmp(p+278,(uint8_t[]){99,130,83,99},4)) return 0;
    for(size_t at=282;at<n;) {
        unsigned id=p[at++]; if(id==255) break; if(!id) continue;
        if(at>=n) break;
        unsigned size=p[at++]; if(size>n-at) break;
        if(id==53 && size==1) return p[at];
        at+=size;
    }
    return 0;
}
static inline size_t ipt_reply(uint8_t out[600],const uint8_t mac[6],const uint8_t xid[4],unsigned type)
{
    memset(out,0,600); memset(out,255,6); memcpy(out+6,ipt_server_mac,6);
    out[12]=8; uint8_t *ip=out+14,*udp=ip+20,*b=udp+8;
    ip[0]=0x45; ip[8]=64; ip[9]=17;
    memcpy(ip+12,ipt_server,4); memset(ip+16,255,4);
    ipt_be16(udp,67); ipt_be16(udp+2,68);
    b[0]=2; b[1]=1; b[2]=6; memcpy(b+4,xid,4);
    memcpy(b+16,ipt_lease,4); memcpy(b+20,ipt_server,4); memcpy(b+28,mac,6);
    memcpy(b+236,(uint8_t[]){99,130,83,99},4);
    const uint8_t options[]={53,1,(uint8_t)type,54,4,192,0,2,1,51,4,0,0,14,16,
                             1,4,255,255,255,0,3,4,192,0,2,1,255};
    memcpy(b+240,options,sizeof(options));
    size_t bytes=240+sizeof(options);
    ipt_be16(udp+4,(unsigned)bytes+8); /* IPv4 permits UDP checksum zero. */
    ipt_be16(ip+2,(unsigned)bytes+28); ipt_be16(ip+10,ipt_sum(ip,20));
    return bytes+42;
}
static inline size_t ipt_arp(uint8_t out[60],const uint8_t mac[6],bool conflict)
{
    memset(out,0,60); memset(out,255,6); memcpy(out+6,ipt_server_mac,6);
    out[12]=8; out[13]=6; uint8_t *a=out+14;
    a[1]=1; a[2]=8; a[4]=6; a[5]=4; a[7]=1;
    memcpy(a+8,ipt_server_mac,6); memcpy(a+14,conflict ? ipt_lease:ipt_server,4);
    memcpy(a+18,mac,6); memcpy(a+24,ipt_lease,4); return 42;
}
