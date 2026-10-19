#!/usr/bin/env python3
"""Create bounded, disposable FTP download fixtures in a NEW explicit host folder and a
NEW unique sd:/ftp/ subdirectory. No recursive deletion or existing-file writes.
Total fixture bytes <35 MiB; largest file exactly32 MiB. Verify SD SHA-256.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import secrets
import sys
from prepare_sd import safe_path

BLOCK=bytes((i*73+19)&255 for i in range(65536))
def digest(path):
    h=hashlib.sha256()
    with path.open('rb') as f:
        for b in iter(lambda:f.read(65536),b''): h.update(b)
    return h.hexdigest()
def make(root,host):
    if root.is_symlink() or host.is_symlink(): raise ValueError('Symlink destination refused')
    root=root.resolve(strict=True)
    if root==Path(root.anchor) or root==Path.home() or not safe_path(root,'luma/payloads').is_dir() or not safe_path(root,'ftp').is_dir():
        raise ValueError('Select the mounted SD root containing luma/payloads and ftp')
    host=host.absolute()
    for parent in (host,*host.parents):
        if parent.is_symlink(): raise ValueError('Symlink host path refused')
    if host.exists() or not host.parent.is_dir(): raise ValueError('Host folder must be new, inside an existing explicit parent')
    name='ftp-read-fixtures-'+secrets.token_hex(6)
    dest=safe_path(root,'ftp/'+name)
    if dest.exists(): raise ValueError('Fixture destination collision')
    host.mkdir();dest.mkdir()
    sizes={'empty.bin':0,'small.bin':31,'unaligned file.bin':513,'concurrent.bin':1024*1024+17,'large32.bin':32*1024*1024}
    sizes.update({'many entries/item %03d.txt'%i:i+1 for i in range(128)})
    records=[]
    for relative,n in sizes.items():
        original=safe_path(host,relative);target=safe_path(dest,relative)
        original.parent.mkdir(exist_ok=True);target.parent.mkdir(exist_ok=True)
        with original.open('xb') as a,target.open('xb') as b:
            remaining=n
            while remaining:
                chunk=BLOCK[:min(remaining,len(BLOCK))]
                if a.write(chunk)!=len(chunk) or b.write(chunk)!=len(chunk): raise OSError('Short fixture write')
                remaining-=len(chunk)
            a.flush();b.flush();os.fsync(a.fileno());os.fsync(b.fileno())
        sha=digest(original)
        if target.stat().st_size!=n or digest(target)!=sha: raise OSError('SD fixture readback failed')
        records.append({'path':relative,'bytes':n,'sha256':sha})
    manifest={'schema':'firmftp-read-fixtures-v1','directory':name,'files':records}
    with (host/'manifest.json').open('x') as f: json.dump(manifest,f,indent=2);f.write('\n')
    return manifest

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--sd-root',type=Path,required=True);p.add_argument('--host-dir',type=Path,required=True);a=p.parse_args()
    try:
        m=make(a.sd_root,a.host_dir);print('Verified %d fixtures in sd:/ftp/%s/; host manifest: %s'%(len(m['files']),m['directory'],a.host_dir/'manifest.json'))
    except (OSError,ValueError) as e:p.exit(1,str(e)+'\n')
if __name__=='__main__':main()
