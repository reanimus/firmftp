#!/usr/bin/env python3
"""Prepare private WPA2 input on an explicit SD card using a hidden prompt.
With wifi_auth=passphrase, create/reuse only m3-psk.txt; the FIRM generates its
own nonce. Legacy auth-file mode still supports older payloads and --renew.
No password argument, firmware copy, or network connection.
"""
import argparse
import getpass
import hashlib
import os
from pathlib import Path
import secrets
import sys
import warnings
from prepare_sd import safe_path
from wifi_config import parse

FILE_SIZE=1148

def selection(root):
    p=safe_path(root,'3ds/firmftp/m3.ini')
    if not p.is_file() or not 0<p.stat().st_size<=512:
        raise ValueError('Existing private M3 configuration is required')
    return parse(p.read_bytes(),'m3-preflight-v1')[1]

def device_mode(root):
    p=safe_path(root,'3ds/firmftp/m3.ini')
    if not p.is_file() or not 0<p.stat().st_size<=512:
        raise ValueError('Existing private M3 configuration is required')
    return parse(p.read_bytes(),'m3-preflight-v1')[0].get('wifi_auth')=='passphrase'

def prepare_device(root,password):
    if read_passphrase(password)!=password:
        raise ValueError('Use 8..63 printable ASCII characters')
    p=safe_path(root,'3ds/firmftp/m3-psk.txt')
    if p.exists():
        if not p.is_file() or p.stat().st_size>65 or read_passphrase(p.read_bytes())!=password:
            raise ValueError('Existing plaintext passphrase file differs; edit it locally. It was not overwritten.')
    else:
        identity=None; complete=False
        try:
            fd=os.open(p,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600)
            st=os.fstat(fd); identity=(st.st_dev,st.st_ino)
            with os.fdopen(fd,'wb') as f:
                if f.write(password)!=len(password): raise OSError('Short plaintext-file write')
                f.flush(); os.fsync(f.fileno())
            if p.read_bytes()!=password: raise OSError('Plaintext-file readback failed')
            complete=True
        finally:
            if identity and not complete and p.exists() and not p.is_symlink():
                st=p.stat()
                if (st.st_dev,st.st_ino)==identity: p.unlink()
    print('Plaintext passphrase ready. The FIRM derives the key and generates a fresh device nonce.')
    print('No auth file or nonce markers were created, changed or removed. Eject normally before launch.')

def make_material(ssid, password, *, plaintext=False):
    if not isinstance(ssid,bytes) or not 1<=len(ssid)<=32: raise ValueError('Invalid SSID length')
    if not isinstance(password,bytes) or not 8<=len(password)<=63 or any(c<32 or c>126 for c in password):
        raise ValueError('Use the WPA2 passphrase: 8..63 printable ASCII characters')
    # Mode2 delegates derivation to the FIRM; never keep a fallback PMK.
    pmk=bytes(32) if plaintext else hashlib.pbkdf2_hmac('sha1',password,ssid,4096,32)
    pool_id=secrets.token_bytes(16)
    nonces=[secrets.token_bytes(32) for _ in range(32)]
    if not any(pool_id) or any(not any(n) for n in nonces) or len(set(nonces))!=32:
        raise ValueError('Random-source check failed; no file was written')
    data=b'FFM3AUTH'+bytes((1,len(ssid),32,2 if plaintext else 1))+pool_id+ssid.ljust(32,b'\0')+pmk+b''.join(nonces)
    return data+hashlib.sha256(data).digest()

def check_existing(data):
    return (len(data)==FILE_SIZE and data[:9]==b'FFM3AUTH\x01' and 1<=data[9]<=32 and
            data[10]==32 and data[11] in (1,2) and any(data[60:92])==(data[11]==1) and
            hashlib.sha256(data[:-32]).digest()==data[-32:])

def read_passphrase(data):
    if not 8<=len(data)<=65: raise ValueError('Invalid plaintext passphrase file')
    if data.endswith(b'\n'):
        data=data[:-1]
        if data.endswith(b'\r'): data=data[:-1]
    if not 8<=len(data)<=63 or any(c<32 or c>126 for c in data):
        raise ValueError('Invalid plaintext passphrase file')
    return data

def prepare(root, password, *, renew=False, plaintext=False):
    if root.is_symlink(): raise ValueError('SD root must not be a symlink')
    root=root.resolve(strict=True)
    if root==Path(root.anchor) or root==Path.home() or not safe_path(root,'luma/payloads').is_dir():
        raise ValueError('Select the mounted SD root containing luma/payloads')
    ssid=selection(root)
    if device_mode(root):
        if renew: raise ValueError('--renew is only for legacy auth-file mode; omit it for device entropy')
        return prepare_device(root,password)
    dest=safe_path(root,'3ds/firmftp/m3-auth.bin')
    old=None
    if dest.exists():
        if not renew: raise ValueError('Private auth file exists; use --renew to explicitly replace it')
        if not dest.is_file() or dest.stat().st_size!=FILE_SIZE or not check_existing(dest.read_bytes()):
            raise ValueError('Refusing to replace an unrecognized auth file')
        old=dest.read_bytes()
    data=make_material(ssid,password,plaintext=plaintext)
    psk=safe_path(root,'3ds/firmftp/m3-psk.txt') if plaintext else None
    if psk is not None and psk.exists():
        if not psk.is_file() or psk.stat().st_size>65 or read_passphrase(psk.read_bytes())!=password:
            raise ValueError('Existing plaintext passphrase file differs; edit that file locally, then retry. It was not overwritten.')
    # Fresh private file, same FAT directory. Explicit --renew permits replacing
    # only the known auth file; never delete nonce markers or user content.
    temporary=safe_path(root,'3ds/firmftp/m3-auth-'+secrets.token_hex(16)+'.tmp')
    created=False; created_psk=False; psk_identity=None; published=False
    try:
        if psk is not None and not psk.exists():
            fd=os.open(psk,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600)
            created_psk=True; st=os.fstat(fd); psk_identity=(st.st_dev,st.st_ino)
            with os.fdopen(fd,'wb') as f:
                if f.write(password)!=len(password): raise OSError('Short plaintext-file write')
                f.flush(); os.fsync(f.fileno())
            if psk.read_bytes()!=password: raise OSError('Plaintext-file readback failed')
        fd=os.open(temporary,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600); created=True
        with os.fdopen(fd,'wb') as f:
            if f.write(data)!=len(data): raise OSError('Short auth-file write')
            f.flush(); os.fsync(f.fileno())
        if temporary.read_bytes()!=data: raise OSError('Auth-file readback failed')
        safe_path(root,'3ds/firmftp/m3-auth.bin')
        if old is None:
            if dest.exists(): raise ValueError('Auth destination changed; retry setup')
        elif not dest.is_file() or dest.read_bytes()!=old:
            raise ValueError('Auth destination changed; original preserved')
        if psk is not None:
            safe_path(root,'3ds/firmftp/m3-psk.txt')
            if psk.stat().st_size>65 or read_passphrase(psk.read_bytes())!=password:
                raise ValueError('Plaintext destination changed; retry setup')
        os.replace(temporary,dest)
        published=True
        if dest.read_bytes()!=data: raise OSError('Published auth-file readback failed')
    finally:
        if created and temporary.exists() and not temporary.is_symlink(): temporary.unlink()
        # Only remove the exact file created by this failed invocation. Existing
        # passphrases, nonce markers and arbitrary user files are never deleted.
        if created_psk and not published and psk.exists() and not psk.is_symlink():
            st=psk.stat()
            if (st.st_dev,st.st_ino)==psk_identity: psk.unlink()
    print('Private WPA2 input prepared; 32 fresh one-use nonces. No secrets printed.')
    if plaintext: print('Plaintext mode: m3-psk.txt contains the Wi-Fi passphrase; the FIRM derives the key.')
    else: print('Derived-key mode: the FIRM reads the saved PMK; any separate plaintext file is ignored.')
    print('Eject the card normally before launching an M3 authentication test.')

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--sd-root',required=True,type=Path)
    ap.add_argument('--renew',action='store_true',help='Explicitly replace only the known private auth file with a new nonce pool')
    ap.add_argument('--plaintext',action='store_true',help='Opt in to m3-psk.txt and on-console derivation; preserves an existing matching text file')
    args=ap.parse_args()
    try:
        if not sys.stdin.isatty(): raise ValueError('Run this command in a local terminal for the hidden password prompt')
        with warnings.catch_warnings():
            warnings.simplefilter('error',getpass.GetPassWarning)
            prompt='WPA2 Wi-Fi passphrase (hidden, saved '+('as plaintext' if args.plaintext or device_mode(args.sd_root) else 'as a derived key')+' on SD): '
            a=getpass.getpass(prompt)
            b=getpass.getpass('Repeat passphrase: ')
        if a!=b: raise ValueError('Passphrases did not match; nothing written')
        try: password=a.encode('ascii')
        except UnicodeEncodeError:
            raise ValueError('Use 8..63 printable ASCII characters for this WPA2 test') from None
        a=b=None
        prepare(args.sd_root,password,renew=args.renew,plaintext=args.plaintext)
        # Python cannot guarantee erasure of immutable secret strings. This
        # short-lived helper exits; plaintext is written only with --plaintext.
    except getpass.GetPassWarning:
        ap.exit(1,'Hidden terminal input unavailable; no passphrase was read\n')
    except (OSError,ValueError,UnicodeError) as e: ap.exit(1,str(e)+'\n')

if __name__=='__main__': main()
