#!/usr/bin/env python3
"""Extract/check a narrowly pinned Wi-Fi blob set from your own decrypted NWM.
No downloads, console keys, encryption support, or writes without --out.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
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

def carve(code,profile):
    if len(code)>MAX_CODE: raise FirmwareError('Code exceeds 8 MiB limit')
    want={b['size']:b for b in profile['blobs']}; found={}; examined=set()
    for i in range(0,len(code)-7,4):
        end,start=struct.unpack_from('<II',code,i)
        if not CODE_BASE<=start<end<=CODE_BASE+len(code): continue
        spec=want.get(end-start)
        if spec is None: continue
        if (start,end) in examined: continue
        if len(examined)>=256: raise FirmwareError('Excessive firmware pointer candidates')
        examined.add((start,end))
        blob=code[start-CODE_BASE:end-CODE_BASE]
        if digest(blob)==spec['sha256']: found[spec['name']]=blob
        if len(found)==len(profile['blobs']): break
    return found

def extract(data,profile):
    code,compressed=module_code(data,profile)
    found=carve(code,profile)
    if len(found)!=len(profile['blobs']) and compressed is None:
        try: found=carve(unpack_code(code),profile)
        except FirmwareError: pass
    missing=[b['name'] for b in profile['blobs'] if b['name'] not in found]
    if missing: raise FirmwareError('Unsupported/missing firmware hashes: '+', '.join(missing)+'. No output written.')
    return found

def no_symlinks(path):
    for p in (path,*path.parents):
        if p.is_symlink(): raise FirmwareError('Symlink paths are refused')

def write_set(out,files,profile):
    out=out.expanduser().absolute(); no_symlinks(out)
    specs={s['name']:s for s in profile['blobs']}
    if set(files)!=set(specs): raise FirmwareError('Incomplete blob set')
    for name,body in files.items():
        if Path(name).name!=name or name in ('.','..') or len(body)!=specs[name]['size'] or digest(body)!=specs[name]['sha256']:
            raise FirmwareError('Unverified blob set')
    # Explicit named profile directory, outside all source/release trees.
    if out.name!=profile['id'] or ROOT==out or ROOT in out.parents:
        raise FirmwareError('Output must be a directory named '+profile['id']+' outside the repository/bundle')
    if not out.parent.is_dir(): raise FirmwareError('Create the explicit parent directory first')
    if out.exists():
        if not out.is_dir() or {p.name for p in out.iterdir()}!=set(files):
            raise FirmwareError('Existing destination is not the exact verified blob set')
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
        for spec in profile['blobs']: print(spec['name'],spec['size'],spec['sha256'])
        if args.out: write_set(args.out,blobs,profile); print('Verified firmware directory:',args.out)
        else: print('Verified; check only, no output written')
    except (OSError,ValueError,KeyError,struct.error) as e: ap.exit(1,str(e)+'\n')
if __name__=='__main__': main()
