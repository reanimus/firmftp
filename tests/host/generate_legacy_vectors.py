#!/usr/bin/env python3
"""Public WPA fixtures; optional regeneration with cryptography 46.0.5.
Independent hashlib/HMAC, cryptography RC4-drop256/AES-wrap; no production code.
"""
import hashlib
import hmac
from pathlib import Path
from cryptography.hazmat.primitives.ciphers import Cipher
from cryptography.hazmat.decrepit.ciphers.algorithms import ARC4
from cryptography.hazmat.primitives.keywrap import aes_key_wrap

pmk=bytes(range(32)); snonce=bytes(range(32,64)); anonce=b'\x55'+bytes(31)
mac=bytes([2,1,2,3,4,5]); ap=bytes([2,6,7,8,9,10])
context=b''.join(sorted([mac,ap])+sorted([snonce,anonce]))
ptk=b''.join(hmac.digest(pmk,b'Pairwise key expansion\0'+context+bytes([i]),'sha1') for i in range(4))[:64]
items={'legacy_ptk':ptk}
for name,wpa1,tkip in [('wpa_tkip',True,True),('wpa_aes',True,False),('rsn_tkip',False,True)]:
    cipher=2 if tkip else 4; ver=1 if tkip else 2; keylen=32 if tkip else 16
    oui=bytes.fromhex('0050f2' if wpa1 else '000fac')
    body=b'\x01\0'+oui+bytes([cipher])+b'\x01\0'+oui+bytes([cipher])+b'\x01\0'+oui+b'\x02'
    ie=(b'\xdd\x16'+oui+b'\x01'+body) if wpa1 else b'\x30\x14'+body+b'\0\0'
    gtk=bytes(range(0xb0,0xb0+keylen)); newgtk=bytes(range(0xd0,0xd0+keylen))
    rsc=bytes.fromhex('0102030405060000'); iv=bytes(range(0x70,0x80))
    def packet(flags,replay,data=b'',nonce=bytes(32),encrypt=False,length=keylen):
        if encrypt:
            if tkip:
                enc=Cipher(ARC4(iv+ptk[16:32]),mode=None).encryptor()
                enc.update(bytes(256)); data=enc.update(data)+enc.finalize()
            else:
                if len(data)%8:data+=b'\xdd'+bytes((-len(data)-1)%8)
                data=aes_key_wrap(ptk[16:32],data)
        out=bytearray(99+len(data)); out[:2]=b'\x02\x03';out[2:4]=(len(out)-4).to_bytes(2,'big')
        out[4]=254 if wpa1 else 2;out[5:7]=flags.to_bytes(2,'big');out[7:9]=length.to_bytes(2,'big')
        out[9:17]=replay.to_bytes(8,'big');out[17:49]=nonce
        if encrypt:out[49:65]=iv
        if flags&0x80 and flags&0x100:out[65:73]=rsc
        out[97:99]=len(data).to_bytes(2,'big');out[99:]=data
        if flags&0x100:out[81:97]=hmac.digest(ptk[:16],out,'md5' if tkip else 'sha1')[:16]
        return out
    def kde(key,index):return bytes([221,len(key)+6])+bytes.fromhex('000fac01')+bytes([index,0])+key
    values={'ie':ie,'gtk':gtk,'newgtk':newgtk,
      'm1':packet(0x88|ver,1,nonce=anonce),
      'm2':packet(0x108|ver,1,ie,nonce=snonce,length=keylen if wpa1 else 0),
      'm3':packet((0x1c8 if wpa1 else 0x13c8)|ver,2,ie if wpa1 else ie+kde(gtk,1),nonce=anonce,encrypt=not wpa1),
      'm4':packet((0x108 if wpa1 else 0x308)|ver,2,length=keylen if wpa1 else 0),
      'group':packet((0x390 if wpa1 else 0x1380)|ver,3,gtk if wpa1 else kde(gtk,1),encrypt=True),
      'group_reply':packet((0x310 if wpa1 else 0x300)|ver,3,length=keylen if wpa1 else 0),
      'rekey':packet((0x3a0 if wpa1 else 0x1380)|ver,4,newgtk if wpa1 else kde(newgtk,2),encrypt=True),
      'rekey_reply':packet((0x320 if wpa1 else 0x300)|ver,4,length=keylen if wpa1 else 0)}
    items.update((name+'_'+k,v) for k,v in values.items())
text='/* Public synthetic WPA1/TKIP, WPA1/AES, WPA2/TKIP fixtures.\n * Generated independently with Python hashlib/HMAC and cryptography46.0.5. */\n#pragma once\n#include <stdint.h>\n'
for name,value in items.items():
    text+=f'static const uint8_t {name}[{len(value)}]={{\n'
    for i in range(0,len(value),16):text+='  '+''.join(f'0x{v:02x},' for v in value[i:i+16])+'\n'
    text+='};\n'
Path(__file__).with_name('legacy_vectors.h').write_text(text)
