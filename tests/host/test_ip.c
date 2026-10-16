/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "m3_ip.h"
#include "ip_fixtures.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static const uint8_t mac[6]={2,1,2,3,4,5};
static uint32_t now;
static void drain(void) { size_t n; while(m3_ip_tx_peek(&n)) m3_ip_tx_submitted(); }
static void clean(void)
{
    m3_ip_stop(); const M3IpResult *r=m3_ip_result();
    assert(r->stopped && r->address_cleared && !r->ready && !r->tx_depth);
    if(r->pbuf_used || r->udp_used || r->mem_used || r->timeouts_used>8)
        fprintf(stderr,"cleanup: pbuf=%u udp=%u heap=%u timers=%u\n",r->pbuf_used,r->udp_used,r->mem_used,r->timeouts_used);
    assert(!r->pbuf_used && !r->udp_used && !r->mem_used && r->timeouts_used<=8);
}
static void conversion(void)
{
    uint8_t eth[M3_ETH_MAX+1]={0},wire[M3_ETH_MAX+11],back[M3_ETH_MAX];
    for(size_t n=14;n<=M3_ETH_MAX;n+=M3_IP_MTU) {
        for(size_t i=0;i<n;++i) eth[i]=(uint8_t)i;
        eth[12]=8; eth[13]=0; size_t wn=sizeof(wire),bn=sizeof(back);
        assert(m3_eth_to_nwm(eth,n,wire,&wn) && wn==n+10);
        assert(m3_nwm_to_eth(wire,wn,back,&bn) && bn==n && !memcmp(eth,back,n));
        wire[1]=2; bn=sizeof(back); assert(!m3_nwm_to_eth(wire,wn,back,&bn) && !bn);
        wire[1]=0; wire[15]^=1; bn=sizeof(back); assert(!m3_nwm_to_eth(wire,wn,back,&bn));
    }
    size_t n=sizeof(wire); assert(!m3_eth_to_nwm(eth,sizeof(eth),wire,&n) && !n);
    n=sizeof(wire); assert(!m3_eth_to_nwm(eth,13,wire,&n));
    eth[12]=0x86; eth[13]=0xdd; n=sizeof(wire); assert(!m3_eth_to_nwm(eth,60,wire,&n));
    eth[12]=8; eth[13]=6; n=69; assert(!m3_eth_to_nwm(eth,60,wire,&n));
}
static void full_mtu_regression(void)
{
    /* Independent NWM fixture: 2-byte NWM + 14-byte MAC + 8-byte SNAP
     * + full 1500-byte IPv4 packet. M4-002 logged size1524, not its contents. */
    uint8_t wire[1525]={0},out[1515]={0};M3FrameInfo f;
    wire[14]=5;wire[15]=228; /* 1508: IP1500 + SNAP8. */
    memcpy(wire+16,(uint8_t[]){0xaa,0xaa,3,0,0,0,8,0},8);
    for(unsigned i=0;i<1500;++i) wire[24+i]=(uint8_t)(i*73+19);
    assert(M3_ETH_MAX==1514 && M3_NWM_MAX==1524);
    for(size_t size=1516;size<=1524;++size) {
        size_t n=sizeof(out);assert(m3_nwm_frame(wire,size,&f)==(size==1524?M3_FRAME_OK:M3_FRAME_TRUNCATED));
        assert(m3_nwm_to_eth(wire,size,out,&n)==(size==1524));
        if(size==1524) {assert(n==1514 && !memcmp(out+14,wire+24,1500));assert(out[1514]==0);}
        else assert(!n);
    }
    size_t n=1513;assert(!m3_nwm_to_eth(wire,1524,out,&n)&&!n);
    assert(m3_nwm_frame(wire,1525,&f)==M3_FRAME_SIZE && f.length_present && f.declared==1508 && f.available==1509);
    wire[15]=229;assert(m3_nwm_frame(wire,1524,&f)==M3_FRAME_LENGTH);
    wire[15]=227;assert(m3_nwm_frame(wire,1524,&f)==M3_FRAME_EXTENT);
    wire[15]=228;wire[1]=2;assert(m3_nwm_frame(wire,1524,&f)==M3_FRAME_HEADER);
    wire[1]=0;wire[19]=1;assert(m3_nwm_frame(wire,1524,&f)==M3_FRAME_SNAP);
}
static void short_frame_regression(void)
{
    /* Synthetic 802.3/SNAP ARP with zero Ethernet minimum-frame padding.
     * M3-003 logged size62 only; this is a hypothesis, not a captured header. */
    uint8_t arp[60],wire[64]={0},out[64]; size_t bytes=ipt_arp(arp,mac,false);
    size_t wn=sizeof(wire),n=sizeof(out);
    assert(m3_eth_to_nwm(arp,bytes,wire,&wn) && wn==52);
    assert(m3_nwm_to_eth(wire,62,out,&n) && n==bytes && !memcmp(out,arp,bytes));
    M3FrameInfo f; assert(m3_nwm_frame(wire,62,&f)==M3_FRAME_OK);
    assert(f.length_present && f.snap_valid && f.declared==36 && f.available==46 && f.padding==10 && f.ethertype==0x806);
    n=bytes; assert(m3_nwm_to_eth(wire,62,out,&n) && n==bytes); /* Capacity excludes padding. */
    n=bytes-1; assert(!m3_nwm_to_eth(wire,62,out,&n) && !n);
    for(size_t size=0;size<52;++size) assert(m3_nwm_frame(wire,size,&f)!=M3_FRAME_OK);
    assert(m3_nwm_frame(wire,51,&f)==M3_FRAME_TRUNCATED);
    for(size_t size=53;size<=64;++size) if(size!=62) assert(m3_nwm_frame(wire,size,&f)==M3_FRAME_EXTENT);
    for(size_t at=52;at<62;++at) {
        wire[at]=1; assert(m3_nwm_frame(wire,62,&f)==M3_FRAME_PADDING); wire[at]=0;
    }
    wire[1]=0x80; assert(m3_nwm_frame(wire,62,&f)==M3_FRAME_HEADER && !f.length_present); wire[1]=0;
    wire[16]=0; assert(m3_nwm_frame(wire,62,&f)==M3_FRAME_SNAP && !f.snap_valid && !f.ethertype); wire[16]=0xaa;
    wire[14]=8; wire[15]=6; assert(m3_nwm_frame(wire,62,&f)==M3_FRAME_LENGTH); /* No DIX guess. */
    wire[14]=0; wire[15]=7; assert(m3_nwm_frame(wire,62,&f)==M3_FRAME_LENGTH);
    assert(m3_nwm_frame(NULL,62,&f)==M3_FRAME_ARGUMENT && !f.length_present && !f.snap_valid && !f.ethertype && !f.padding);
    assert(m3_nwm_frame(wire,62,NULL)==M3_FRAME_ARGUMENT);
    /* Every legal declared length/padding boundary, bounded zero-only surplus. */
    for(unsigned len=8;len<=46;++len) {
        memset(wire,0,sizeof(wire)); wire[15]=(uint8_t)len;
        memcpy(wire+16,(uint8_t[]){0xaa,0xaa,3,0,0,0,8,0},8);
        assert(!m3_nwm_frame(wire,62,&f) && f.padding==46-len);
        n=sizeof(out); assert(m3_nwm_to_eth(wire,62,out,&n) && n==len+6);
    }
}
static void unsupported_protocols(void)
{
    uint8_t wire[62]={0},out[64]; M3FrameInfo f;
    wire[15]=46; memcpy(wire+16,(uint8_t[]){0x42,0x42,3},3);
    assert(m3_nwm_frame(wire,sizeof(wire),&f)==M3_FRAME_SNAP && !f.llc_snap && !f.snap_valid && !f.ethertype);
    size_t n=sizeof(out); assert(!m3_nwm_to_eth(wire,sizeof(wire),out,&n) && !n);
    /* Never reinterpret an unknown SNAP OUI as IP or EAPOL. */
    memcpy(wire+16,(uint8_t[]){0xaa,0xaa,3,0x12,0x34,0x56,0x88,0x8e},8);
    assert(m3_nwm_frame(wire,sizeof(wire),&f)==M3_FRAME_SNAP && f.llc_snap && !f.snap_valid && !f.ethertype);
    n=sizeof(out); assert(!m3_nwm_to_eth(wire,sizeof(wire),out,&n) && !n);
    /* Bad envelopes cannot use unsupported-protocol dispatch to bypass bounds. */
    wire[15]=47; assert(m3_nwm_frame(wire,62,&f)==M3_FRAME_TRUNCATED);
    wire[15]=45; assert(m3_nwm_frame(wire,61,&f)==M3_FRAME_SNAP);
    wire[60]=1; wire[15]=36; assert(m3_nwm_frame(wire,62,&f)==M3_FRAME_PADDING);
    assert(m3_nwm_frame(wire,61,&f)==M3_FRAME_EXTENT);
    /* Common LLC needs three bytes; SNAP specifically still needs eight. */
    for(unsigned length=0;length<8;++length) {
        memset(wire,0,sizeof(wire)); wire[15]=(uint8_t)length;
        memcpy(wire+16,(uint8_t[]){0x42,0x42,3},3);
        assert(m3_nwm_frame(wire,16+length,&f)==(length<3 ? M3_FRAME_SIZE:M3_FRAME_SNAP));
        assert(m3_nwm_frame(wire,62,&f)==(length<3 ? M3_FRAME_LENGTH:M3_FRAME_SNAP));
        memcpy(wire+16,(uint8_t[]){0xaa,0xaa,3},3);
        assert(m3_nwm_frame(wire,16+length,&f)==(length<3 ? M3_FRAME_SIZE:M3_FRAME_LENGTH));
    }
    assert(m3_nwm_frame(NULL,62,&f)==M3_FRAME_ARGUMENT && !f.length_present && !f.llc_snap && !f.snap_valid && !f.ethertype);
}
static void exchange(bool conflict)
{
    assert(m3_ip_start(mac,0x12345678,now)); assert(!m3_ip_start(mac,1,now));
    size_t n; const uint8_t *p=m3_ip_tx_peek(&n); assert(p && ipt_dhcp_type(p,n)==1);
    uint8_t xid[4],reply[600]; memcpy(xid,p+46,4); m3_ip_tx_submitted();
    size_t bytes=ipt_reply(reply,mac,xid,2); reply[46]^=1;
    m3_ip_input(reply,bytes); assert(!m3_ip_tx_peek(&n) && !m3_ip_result()->ready);
    reply[46]^=1; m3_ip_input(reply,bytes);
    p=m3_ip_tx_peek(&n); assert(p && ipt_dhcp_type(p,n)==3 && !memcmp(p+46,xid,4));
    m3_ip_tx_submitted(); bytes=ipt_reply(reply,mac,xid,5); m3_ip_input(reply,bytes);
    assert(!m3_ip_result()->ready); /* Address conflict detection precedes use. */
    if(conflict) {
        uint8_t a[60]; m3_ip_input(a,ipt_arp(a,mac,true));
        bool declined=false;
        while((p=m3_ip_tx_peek(&n))) { if(ipt_dhcp_type(p,n)==4) declined=true; m3_ip_tx_submitted(); }
        assert(declined && !m3_ip_result()->ready && !m3_ip_result()->lease_obtained);
        clean(); return;
    }
    unsigned probes=0;
    for(unsigned i=0;i<750 && !m3_ip_result()->ready;++i) {
        now+=20; m3_ip_tick(now);
        while((p=m3_ip_tx_peek(&n))) { if(n>=42 && p[13]==6) ++probes; m3_ip_tx_submitted(); }
    }
    if(!m3_ip_result()->ready || probes<3) fprintf(stderr,"DHCP state=%u ready=%u probes=%u now=%u tx=%u udp=%u\n",m3_ip_result()->dhcp_state,m3_ip_result()->ready,probes,now,m3_ip_result()->tx_queued,m3_ip_result()->udp_received);
    assert(m3_ip_result()->ready && m3_ip_result()->lease_obtained && probes>=3);
    assert(!memcmp(m3_ip_result()->lease,ipt_lease,4));
    assert(!m3_ip_result()->pbuf_used && m3_ip_result()->udp_used==1);
}
static void traffic(void)
{
    uint8_t arp[60]; size_t bytes=ipt_arp(arp,mac,false),n;
    m3_ip_input(arp,bytes); const uint8_t *p=m3_ip_tx_peek(&n);
    assert(p && n>=42 && p[21]==2 && !memcmp(p,ipt_server_mac,6)); m3_ip_tx_submitted();
    uint8_t echo[59]={0}; memcpy(echo,mac,6); memcpy(echo+6,ipt_server_mac,6); echo[12]=8;
    uint8_t *ip=echo+14,*icmp=ip+20; ip[0]=0x45; ipt_be16(ip+2,45); ip[8]=64; ip[9]=1;
    memcpy(ip+12,ipt_server,4); memcpy(ip+16,ipt_lease,4); ipt_be16(ip+10,ipt_sum(ip,20));
    icmp[0]=8; icmp[5]=42; icmp[7]=1;
    for(unsigned i=8;i<25;++i) icmp[i]=(uint8_t)i;
    ipt_be16(icmp+2,ipt_sum(icmp,25)); m3_ip_input(echo,sizeof(echo));
    p=m3_ip_tx_peek(&n); assert(p && n==sizeof(echo) && p[34]==0 && !ipt_sum(p+34,25));
    assert(!memcmp(p+26,ipt_lease,4) && !memcmp(p+30,ipt_server,4) && !memcmp(p+42,echo+42,17));
    m3_ip_tx_submitted();
    /* Actual lwIP full-MTU ICMP request/reply, not only frame conversion. */
    uint8_t large[M3_ETH_MAX]={0};memcpy(large,echo,sizeof(echo));
    ip=large+14;icmp=ip+20;ipt_be16(ip+2,M3_IP_MTU);ipt_be16(ip+10,0);ipt_be16(ip+10,ipt_sum(ip,20));
    ipt_be16(icmp+2,0);ipt_be16(icmp+2,ipt_sum(icmp,M3_IP_MTU-20));
    m3_ip_input(large,sizeof(large));p=m3_ip_tx_peek(&n);
    assert(p && n==1514 && p[34]==0 && !ipt_sum(p+34,1480));
    uint8_t full_wire[M3_NWM_MAX];size_t full_n=sizeof(full_wire);
    assert(m3_eth_to_nwm(p,n,full_wire,&full_n) && full_n==1524);m3_ip_tx_submitted();
    for(unsigned i=0;i<5;++i) m3_ip_input(arp,bytes);
    assert(m3_ip_result()->tx_depth==4 && m3_ip_result()->tx_full==1 && !m3_ip_result()->pbuf_used);
    clean(); assert(m3_ip_result()->tx_discarded==4);
    assert(m3_ip_result()->dhcp_state_before_stop==10 && m3_ip_result()->dhcp_state==0);
    assert((m3_ip_result()->dhcp_states_seen&((1<<6)|(1<<1)|(1<<8)|(1<<10)))==((1<<6)|(1<<1)|(1<<8)|(1<<10)));
    m3_ip_input(echo,sizeof(echo)); assert(!m3_ip_tx_peek(&n)); /* Closed link cannot transmit. */
}
static void fuzz(void)
{
    now+=10000; assert(m3_ip_start(mac,123,now)); drain(); uint32_t seed=42;
    for(unsigned i=0;i<20000;++i) {
        seed=1664525*seed+1013904223; size_t n=seed%1600; uint8_t *p=malloc(n ? n:1); assert(p);
        for(size_t j=0;j<n;++j) { seed=1664525*seed+1013904223; p[j]=(uint8_t)(seed>>24); }
        if(n>=14) { memcpy(p,mac,6); p[12]=8; p[13]=(i&1) ? 0:6; }
        m3_ip_input(p,n); uint8_t out[M3_ETH_MAX]; size_t cap=sizeof(out);
        (void)m3_nwm_to_eth(p,n,out,&cap); free(p); drain();
        assert(!m3_ip_result()->pbuf_used && m3_ip_result()->mem_used<16384);
    }
    clean();
}
static void invalid_lease(void)
{
    now+=10000; assert(m3_ip_start(mac,1234,now)); size_t n;
    const uint8_t *p=m3_ip_tx_peek(&n); assert(p && ipt_dhcp_type(p,n)==1);
    uint8_t xid[4],reply[600]; memcpy(xid,p+46,4); m3_ip_tx_submitted();
    size_t bytes=ipt_reply(reply,mac,xid,2); m3_ip_input(reply,bytes); drain();
    bytes=ipt_reply(reply,mac,xid,5); memcpy(reply+58,(uint8_t[]){127,0,0,42},4);
    m3_ip_input(reply,bytes);
    for(unsigned i=0;i<600;++i) { now+=20; m3_ip_tick(now); drain(); }
    assert(!m3_ip_result()->ready && !m3_ip_result()->lease_obtained); clean();
}
int main(void)
{
    assert(!m3_ip_start(NULL,1,0)); assert(!m3_ip_start((uint8_t[]){1,0,0,0,0,0},1,0));
    conversion(); full_mtu_regression(); short_frame_regression(); unsupported_protocols(); now=UINT32_MAX-2000; exchange(false); traffic();
    now+=10000; exchange(true); invalid_lease(); fuzz();
    puts("lwIP host: DHCP wire exchange, wraparound timers, ACD conflict, ARP/ICMP, bounded queue, link cleanup and 20000 malformed Ethernet inputs passed");
}
