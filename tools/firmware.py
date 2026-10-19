#!/usr/bin/env python3
"""Extract/check Wi-Fi blobs from your own decrypted NWM; unfamiliar hashes warn.
No downloads, console keys, encryption support, or writes without --out.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[1]
# The installed bundle carries this file beside the helper; source uses config/.
PROFILE_FILE=Path(__file__).with_name('firmware-profiles.json')
if not PROFILE_FILE.is_file(): PROFILE_FILE=ROOT/'config/firmware-profiles.json'
MAX_INPUT=16*1024*1024
MAX_CODE=8*1024*1024
CODE_BASE=0x100000

class FirmwareError(ValueError): pass

def digest(data): return hashlib.sha256(data).hexdigest()
def u32(data,off): return struct.unpack_from('<I',data,off)[0]
def bounded_slice(data,offset,size):
    if offset<0 or size<0 or offset>len(data) or size>len(data)-offset:
        raise FirmwareError('Truncated/out-of-range module section')
    return data[offset:offset+size]

def unpack_code(data):
    """Strict backwards LZSS, matching GodMode9's offset semantics (+2 at out).
    Reject invalid references instead of donor Python's speculative clamp.
    """
    if len(data)<8: raise FirmwareError('Truncated backwards-LZSS footer')
    packed,extra=struct.unpack_from('<II',data,len(data)-8)
    size=packed&0xffffff; header=packed>>24
    if not 8<=header<=size<=len(data) or extra==0 or len(data)+extra>MAX_CODE:
        raise FirmwareError('Invalid/excessive backwards-LZSS sizes')
    start=len(data)-size; inp=len(data)-header; end=len(data)+extra; out=end
    buf=bytearray(end); buf[:len(data)]=data
    while inp>start and out>start:
        if out<inp: raise FirmwareError('Backwards-LZSS stream overlap')
        inp-=1; flags=buf[inp]
        for bit in range(7,-1,-1):
            if inp==start or out==start: break
            if flags&(1<<bit):
                if inp-start<2: raise FirmwareError('Truncated backwards-LZSS reference')
                inp-=2; code=buf[inp]|buf[inp+1]<<8
                count=(code>>12)+3; offset=(code&4095)+2
                if count>out-start or out+offset>=end or out-count<inp:
                    raise FirmwareError('Invalid backwards-LZSS reference')
                for _ in range(count):
                    value=buf[out+offset]; out-=1; buf[out]=value
            else:
                if out-1<inp-1: raise FirmwareError('Invalid backwards-LZSS literal')
                inp-=1; out-=1; buf[out]=buf[inp]
    if inp!=start or out!=start: raise FirmwareError('Incomplete backwards-LZSS stream')
    return bytes(buf)

def module_code(data,profile):
    if len(data)>MAX_INPUT: raise FirmwareError('Input exceeds 16 MiB limit')
    if data[0x100:0x104]!=b'NCCH':
        if len(data)>MAX_CODE: raise FirmwareError('Raw code exceeds 8 MiB limit')
        return data,None
    if len(data)<0x200: raise FirmwareError('Truncated NCCH header')
    if not data[0x18f]&4: raise FirmwareError('Encrypted NCCH: use GodMode9 Decrypt file (0:/gm9/out)')
    if data[0x118:0x120][::-1].hex()!=profile['nwm_program_id']:
        raise FirmwareError('Wrong NCCH program ID; expected NWM 0004013000002d02')
    declared=u32(data,0x104)*512
    if declared<0x200 or declared>len(data): raise FirmwareError('Invalid NCCH content size')
    off=u32(data,0x1a0)*512; size=u32(data,0x1a4)*512
    if off<0x200 or size<0x200 or off+size>declared: raise FirmwareError('Invalid NCCH ExeFS span')
    exefs=bounded_slice(data,off,size); entries=[]; spans=[]
    for i in range(10):
        name,rel,n=struct.unpack_from('<8sII',exefs,16*i)
        if not name.strip(b'\0'): continue
        if not n or rel>size-512 or n>size-512-rel: raise FirmwareError('Invalid ExeFS entry span')
        if any(rel<a+b and a<rel+n for a,b in spans): raise FirmwareError('Overlapping ExeFS entries')
        spans.append((rel,n))
        if name==b'.code\0\0\0': entries.append(bounded_slice(exefs,512+rel,n))
    if len(entries)!=1: raise FirmwareError('Expected exactly one ExeFS .code')
    code=entries[0]
    if len(code)>MAX_CODE: raise FirmwareError('Code exceeds 8 MiB limit')
    exthdr_size=u32(data,0x180)
    if exthdr_size<0x400 or 0x200+exthdr_size>off: raise FirmwareError('Invalid NWM extended header')
    compressed=bool(data[0x20d]&1)
    return (unpack_code(code) if compressed else code),compressed

def valid_blob_size(spec,size):
    return 0<size<=43000 if spec['name']=='main_type4.bin' else size==spec['size']

def expanded_main_size(data,limit):
    """Validate the Atheros tag/varint stream, matching radio_lz_size()."""
    if not data or len(data)>43000: raise FirmwareError('Invalid main firmware size')
    padded=data+b'\0'*((-len(data))%4); at=1; expanded=0
    def varint():
        nonlocal at
        value=0
        for _ in range(5):
            if at>=len(padded) or value>0xffffffff>>7:
                raise FirmwareError('Invalid firmware varint')
            byte=padded[at]; at+=1; value=(value<<7)|(byte&127)
            if not byte&128: return value
        raise FirmwareError('Invalid firmware varint')
    while at<len(padded):
        byte=padded[at]; at+=1; count=1
        if byte==data[0]:
            count=varint()
            if count:
                distance=varint()
                if not distance or distance>expanded or count>distance:
                    raise FirmwareError('Invalid firmware backreference')
            else: count=1
        if count>limit-expanded: raise FirmwareError('Firmware expansion exceeds target RAM')
        expanded+=count
    if not expanded: raise FirmwareError('Empty firmware expansion')
    return expanded

def validate_set(files,profile):
    specs={s['name']:s for s in profile['blobs']}
    if set(files)!=set(specs): raise FirmwareError('Incomplete blob set')
    for name,body in files.items():
        if Path(name).name!=name or name in ('.','..') or not valid_blob_size(specs[name],len(body)):
            raise FirmwareError('Invalid blob size/name')
    expanded_main_size(files['main_type4.bin'],
                       int(profile['dataset_load'],16)-int(profile['main_load'],16))

def mismatched_blobs(files,profile):
    return [b['name'] for b in profile['blobs'] if digest(files[b['name']])!=b['sha256']]

def carve(code,profile):
    """Select type 4 by its slot in the validated NWM literal pool.
    The operator observed this layout in all 194 release files examined. The
    alternative, unobserved older GBATEK layout is deliberately unsupported.
    """
    if len(code)>MAX_CODE: raise FirmwareError('Code exceeds 8 MiB limit')
    slots=(0x20,0x10,0x2c,0x38); found=None
    for offset in range(0,len(code)-0x40+1,4):
        if (u32(code,offset),u32(code,offset+4),u32(code,offset+0x28),u32(code,offset+0x34)) != (0x524c00,0x3ed,0x53fe18,0x527000):
            continue
        if found is not None: raise FirmwareError('Ambiguous NWM literal pools')
        found={}; spans=[]
        for spec,slot in zip(profile['blobs'],slots):
            end,start=struct.unpack_from('<II',code,offset+slot)
            if not CODE_BASE<=start<end<=CODE_BASE+len(code):
                raise FirmwareError('Invalid firmware pool pointer')
            start-=CODE_BASE; end-=CODE_BASE
            if start<offset+0x40 and offset<end:
                raise FirmwareError('Firmware overlaps its literal pool')
            if any(start<b and a<end for a,b in spans):
                raise FirmwareError('Overlapping firmware blobs')
            spans.append((start,end)); found[spec['name']]=code[start:end]
    if found is None: raise FirmwareError('NWM literal pool not found/supported')
    return found

def extract(data,profile):
    code,compressed=module_code(data,profile)
    try: found=carve(code,profile)
    except FirmwareError as original:
        if compressed is not None: raise
        try: unpacked=unpack_code(code)
        except FirmwareError: raise original from None
        found=carve(unpacked,profile)
    validate_set(found,profile)
    return found

def no_symlinks(path):
    for p in (path,*path.parents):
        if p.is_symlink(): raise FirmwareError('Symlink paths are refused')

def write_set(out,files,profile):
    out=out.expanduser().absolute(); no_symlinks(out)
    validate_set(files,profile)
    # Explicit named profile directory, outside all source/release trees.
    if out.name!=profile['id'] or ROOT==out or ROOT in out.parents:
        raise FirmwareError('Output must be a directory named '+profile['id']+' outside the repository/bundle')
    if not out.parent.is_dir(): raise FirmwareError('Create the explicit parent directory first')
    if out.exists():
        if not out.is_dir() or {p.name for p in out.iterdir()}!=set(files):
            raise FirmwareError('Existing destination is not the exact blob set')
        for name,body in files.items():
            p=out/name; no_symlinks(p)
            if not p.is_file() or p.read_bytes()!=body: raise FirmwareError('Existing blob differs; refusing overwrite')
        return
    temp=Path(tempfile.mkdtemp(prefix='.'+profile['id']+'-',dir=out.parent))
    made=[]; reserved=False
    try:
        for name,body in files.items():
            p=temp/name
            with p.open('xb') as f:
                made.append(p); f.write(body); f.flush(); os.fsync(f.fileno())
        # All input validated and all files closed before publishing the directory.
        out.mkdir(exist_ok=False); reserved=True
        temp.rename(out)
        reserved=False
    finally:
        if temp.exists():
            for p in made: p.unlink()
            temp.rmdir()
        if reserved:
            try: out.rmdir() # Only our exclusively created, empty directory.
            except OSError: pass # Never remove another writer's contents.

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('nwm',type=Path,help='Own decrypted NWM .app/.cxi or .code; never a full NAND dump')
    ap.add_argument('--profile',default='ar6014-nwm-11264')
    ap.add_argument('--out',type=Path,help='Explicit NEW profile directory outside the repo; omit to check only')
    args=ap.parse_args()
    try:
        profiles=json.loads(PROFILE_FILE.read_text())['profiles']
        profile=next((p for p in profiles if p['id']==args.profile),None)
        if profile is None: raise FirmwareError('Unsupported firmware profile')
        no_symlinks(args.nwm.absolute())
        with args.nwm.open('rb') as f: data=f.read(MAX_INPUT+1)
        blobs=extract(data,profile)
        for spec in profile['blobs']:
            body=blobs[spec['name']]
            print(spec['name'],len(body),digest(body))
        if mismatched_blobs(blobs,profile):
            print('WARNING: Wi-Fi firmware differs from the tested version; compatibility may be affected',file=sys.stderr)
        if args.out: write_set(args.out,blobs,profile); print('Firmware directory:',args.out)
        else: print('Validated structure; check only, no output written')
    except (OSError,ValueError,KeyError,struct.error) as e: ap.exit(1,str(e)+'\n')
if __name__=='__main__': main()
