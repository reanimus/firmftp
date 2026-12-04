#!/usr/bin/env python3
"""Create private read-only FTP configuration on an explicitly selected SD.
Prompts hide credentials. Existing config is preserved; edit it locally to change
settings. FTP is plaintext and intended for a trusted LAN. No network or NAND I/O.
"""
import argparse
import getpass
import os
import re
from pathlib import Path
import sys
import warnings
from prepare_sd import safe_path

DEFAULTS='schema=m4-v1\nmode=ftp\nexport_root=sd:/ftp/\nusername=\npassword=\nport=2121\npassive_first=50010\npassive_last=50073\nmax_sessions=4\nallow_writes=0\n'

def parse(data, *, public=False, configurable_root=False):
    if not isinstance(data,bytes) or not 0<len(data)<=512: raise ValueError('Invalid FTP configuration size')
    if any(b<32 and b not in (10,13) or b>126 for b in data): raise ValueError('FTP configuration must be printable ASCII')
    values={}
    for raw in data.split(b'\n'):
        line=raw[:-1] if raw.endswith(b'\r') else raw
        if len(line)>127 or b'\r' in line: raise ValueError('Invalid FTP configuration line')
        if not line or line.startswith(b'#'): continue
        k,sep,v=line.partition(b'=')
        if not sep or k in values: raise ValueError('Invalid or duplicate FTP setting')
        values[k]=v
    expected={line.split('=',1)[0].encode() for line in DEFAULTS.splitlines()}
    if set(values)-{b'upload_mode',b'mdns_hostname',b'write_protect'} not in (expected,expected-{b'allow_writes'}) or values[b'schema']!=b'm4-v1' or (not configurable_root and values[b'export_root']!=b'sd:/ftp/') or values[b'mode'] not in (b'ftp',b'memory'):
        raise ValueError('Unsupported FTP configuration')
    if configurable_root:
        from export_root import relative
        relative(values[b'export_root'].decode('ascii'))
    if values.get(b'upload_mode',b'staged') not in (b'staged',b'direct'):raise ValueError('Invalid upload mode')
    hostname=values.get(b'mdns_hostname',b'')
    if hostname and not re.fullmatch(rb'[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?',hostname):raise ValueError('Invalid mDNS hostname')
    values.setdefault(b'allow_writes',b'0')
    if values[b'allow_writes'] not in (b'0',b'1') or (public and values[b'allow_writes']!=b'0'):
        raise ValueError('Invalid upload authorization setting')
    if b'write_protect' in values and (values[b'write_protect'] not in (b'0',b'1') or (public and values[b'write_protect']!=b'1')):
        raise ValueError('Invalid write protection setting')
    for key,maximum in ((b'username',32),(b'password',64)):
        if not (0 if public else 1)<=len(values[key])<=maximum: raise ValueError('Invalid FTP credential length')
        if public and values[key]: raise ValueError('Public config must not contain credentials')
    if b':' in values[b'username']: raise ValueError('Colon is not supported in FTP usernames')
    nums={}
    for k in (b'port',b'passive_first',b'passive_last',b'max_sessions'):
        v=values[k]
        if not v or any(b<48 or b>57 for b in v) or len(v)>5: raise ValueError('Invalid FTP resource setting')
        nums[k]=int(v)
    port,first,last,limit=(nums[k] for k in (b'port',b'passive_first',b'passive_last',b'max_sessions'))
    if not 1024<=port<=65535 or not 1024<=first<=last<=65535 or last-first>255 or not 1<=limit<=32 or last-first+1<limit or first<=port<=last:
        raise ValueError('FTP ports/session limit exceed supported resources')
    return {k.decode():v.decode() for k,v in values.items()}

def prepare(root,user,password,sessions=4):
    if root.is_symlink(): raise ValueError('SD root must not be a symlink')
    root=root.resolve(strict=True)
    if root==Path(root.anchor) or root==Path.home() or not safe_path(root,'luma/payloads').is_dir() or not safe_path(root,'ftp').is_dir():
        raise ValueError('Select the mounted SD root containing luma/payloads and ftp')
    if not isinstance(user,str) or not isinstance(password,str) or any(c in user+password for c in '\r\n'):
        raise ValueError('Credentials must be single-line printable ASCII')
    text=DEFAULTS.replace('username=\n','username='+user+'\n').replace('password=\n','password='+password+'\n').replace('max_sessions=4\nallow_writes=0\n','max_sessions='+str(sessions)+'\n')
    try: data=text.encode('ascii')
    except UnicodeEncodeError: raise ValueError('Credentials must be printable ASCII') from None
    parse(data)
    dest=safe_path(root,'3ds/firmftp/m4.ini')
    if dest.exists():
        if dest.is_file() and dest.read_bytes()==data: return
        raise ValueError('Existing FTP configuration preserved; edit that file locally to change it')
    identity=None;ok=False
    try:
        fd=os.open(dest,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600);st=os.fstat(fd);identity=(st.st_dev,st.st_ino)
        with os.fdopen(fd,'wb') as f:
            if f.write(data)!=len(data): raise OSError('Short configuration write')
            f.flush();os.fsync(f.fileno())
        if dest.read_bytes()!=data: raise OSError('Configuration readback mismatch')
        ok=True
    finally:
        if identity and not ok and dest.exists() and not dest.is_symlink():
            st=dest.stat()
            if (st.st_dev,st.st_ino)==identity: dest.unlink()

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--sd-root',type=Path,required=True);p.add_argument('--sessions',type=int,default=4,choices=range(1,33))
    a=p.parse_args()
    try:
        if not sys.stdin.isatty(): raise ValueError('Run locally in a terminal for hidden credential prompts')
        with warnings.catch_warnings():
            warnings.simplefilter('error',getpass.GetPassWarning)
            user=getpass.getpass('FTP username (hidden): ');password=getpass.getpass('FTP password (hidden, stored on SD): ')
            if password!=getpass.getpass('Repeat FTP password: '): raise ValueError('Passwords did not match; nothing written')
        prepare(a.sd_root,user,password,a.sessions)
        print('Private read-only FTP configuration ready. Credentials were not printed. Eject normally before launch.')
    except (OSError,ValueError,getpass.GetPassWarning): p.exit(1,'FTP setup failed; no secrets printed. Check destination, credential lengths and existing configuration.\n')

if __name__=='__main__': main()
