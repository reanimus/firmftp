#!/usr/bin/env python3
"""Optional public-fixture regeneration; needs cryptography 46.0.5, not a build dependency."""
import hashlib
import hmac
from pathlib import Path
from cryptography.hazmat.primitives.keywrap import aes_key_wrap

pmk=bytes(range(32))
snonce=bytes(range(32,64))
anonce=bytes([0x55])+bytes(31)
mac=bytes([2,1,2,3,4,5]); ap=bytes([2,6,7,8,9,10])
data=b''.join(sorted([mac,ap])+sorted([snonce,anonce]))
ptk=b''.join(hmac.new(pmk,b'Pairwise key expansion\0'+data+bytes([i]),hashlib.sha1).digest() for i in range(3))[:48]
rsn=bytes.fromhex('30140100000fac040100000fac040100000fac028000')
mixed=bytes.fromhex('30180100000fac040100000fac040200000fac02000fac088c00')
xe=bytes.fromhex('f40120')
gtk=bytes(range(0xb0,0xc0)); rsc=bytes.fromhex('0102030405060000')
kde=bytes.fromhex('dd16000fac010100')+gtk

def packet(plain):
    if len(plain)%8:
        plain+=b'\xdd'+bytes((-len(plain)-1)%8)
    wrapped=aes_key_wrap(ptk[16:32],plain)
    out=bytearray(99+len(wrapped)); out[:9]=bytes.fromhex('020300000213ca0010')
    out[2:4]=(len(out)-4).to_bytes(2,'big'); out[16]=2; out[17:49]=anonce; out[65:73]=rsc
    out[97:99]=len(wrapped).to_bytes(2,'big'); out[99:]=wrapped
    out[81:97]=hmac.new(ptk[:16],out,hashlib.sha1).digest()[:16]
    return out

m4=bytearray(99); m4[:9]=bytes.fromhex('0203005f02030a0000'); m4[16]=2
m4[81:97]=hmac.new(ptk[:16],m4,hashlib.sha1).digest()[:16]
items={
    'key_ap_rsn':rsn,'key_gtk':gtk,'key_rsc':rsc,'key_full_m3':packet(rsn+kde),'key_m4':m4,
    'key_rsn_mismatch':packet(rsn[:-2]+bytes([0,0])+kde),
    'key_missing_gtk':packet(rsn), 'key_duplicate_gtk':packet(rsn+kde+kde),
    'key_unknown_ie':packet(rsn+kde+bytes([1,0])),
    'key_bad_padding':packet(rsn+kde+bytes([221,1])),
    'key_mixed_ap_rsn':mixed,'key_rsnxe':xe,'key_mixed_m3':packet(mixed+xe+kde),
    'key_missing_rsnxe':packet(mixed+kde), 'key_bad_rsnxe':packet(mixed+bytes.fromhex('f40100')+kde),
}
text='/* Public synthetic WPA2 fixtures generated independently with Python\n * cryptography 46.0.5 AES key wrap and hashlib/hmac. No console captures. */\n#pragma once\n#include <stdint.h>\n'
for name,value in items.items():
    text+=f'static const uint8_t {name}[{len(value)}]={{\n'
    for i in range(0,len(value),16):
        text+='    '+''.join(f'0x{v:02x},' for v in value[i:i+16])+'\n'
    text+='};\n'
Path(__file__).with_name('key_vectors.h').write_text(text)
