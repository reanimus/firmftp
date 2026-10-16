#!/usr/bin/env python3
"""Optional public group-key fixtures; cryptography46.0.5, never a build dependency."""
import hashlib
import hmac
from pathlib import Path
from cryptography.hazmat.primitives.keywrap import aes_key_wrap

pmk=bytes(range(32)); snonce=bytes(range(32,64)); anonce=bytes([0x55])+bytes(31)
mac=bytes([2,1,2,3,4,5]); ap=bytes([2,6,7,8,9,10])
data=b''.join(sorted([mac,ap])+sorted([snonce,anonce]))
ptk=b''.join(hmac.digest(pmk,b'Pairwise key expansion\0'+data+bytes([i]),'sha1') for i in range(3))[:48]
old=bytes(range(0xb0,0xc0)); new=bytes(range(0xd0,0xe0)); third=bytes(range(0xe0,0xf0))
rsc=bytes.fromhex('0100000000000000')
def kde(key,index): return bytes.fromhex('dd16000fac01')+bytes([index,0])+key
def packet(plain,replay=3):
    if len(plain)%8: plain+=b'\xdd'+bytes((-len(plain)-1)%8)
    wrapped=aes_key_wrap(ptk[16:32],plain)
    out=bytearray(99+len(wrapped)); out[:9]=bytes.fromhex('020300000213820000')
    out[2:4]=(len(out)-4).to_bytes(2,'big'); out[9:17]=replay.to_bytes(8,'big'); out[65:73]=rsc
    out[97:99]=len(wrapped).to_bytes(2,'big'); out[99:]=wrapped
    out[81:97]=hmac.digest(ptk[:16],out,'sha1')[:16]; return out
def reply(replay):
    out=bytearray(99); out[:9]=bytes.fromhex('0203005f0203020000'); out[9:17]=replay.to_bytes(8,'big')
    out[81:97]=hmac.digest(ptk[:16],out,'sha1')[:16]; return out
items={
 'group_gtk':new,'group_third_gtk':third,'group_rsc':rsc,
 'group_first':packet(kde(new,2)), 'group_reply':reply(3),
 'group_retry':packet(kde(new,2),4),'group_retry_reply':reply(4),
 'group_same_initial':packet(kde(old,1)), 'group_alias':packet(kde(old,2)),
 'group_same_slot':packet(kde(new,1)),
 'group_third':packet(kde(third,1),5),'group_retired':packet(kde(old,1),6),
 'group_missing':packet(bytes.fromhex('30140100000fac040100000fac040100000fac028000')),
 'group_duplicate':packet(kde(new,2)+kde(new,2)),
 'group_unknown':packet(kde(new,2)+bytes([1,0])),
 'group_padding':packet(kde(new,2)+bytes([221,0,0,0,0,0,0,0])),
 'group_bad_padding':packet(kde(new,2)+bytes([221,0,0,0,0,0,0,1])),
 'group_tx_bit':packet(kde(new,6)),
}
text='/* Public synthetic group-key fixtures: independent Python hashlib/HMAC\n * and cryptography46.0.5 AES-wrap. No radio captures or private material. */\n#pragma once\n#include <stdint.h>\n'
for name,value in items.items():
    text+=f'static const uint8_t {name}[{len(value)}]={{\n'
    for i in range(0,len(value),16): text+='    '+''.join(f'0x{v:02x},' for v in value[i:i+16])+'\n'
    text+='};\n'
Path(__file__).with_name('group_vectors.h').write_text(text)
