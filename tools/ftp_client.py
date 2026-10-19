#!/usr/bin/env python3
"""FTP disposable upload and reliability checks. Prepare a unique SD fixture folder first, then
run the client from a local terminal. Never delete or overwrite host/SD files.
FTP writes only within the generated folder; the overwrite test targets its
explicit disposable sentinel. Private addresses/credentials never enter reports.
"""
import argparse
import concurrent.futures
from contextlib import nullcontext
import ftplib
import getpass
import hashlib
import io
import ipaddress
import json
import os
from pathlib import Path
import re
import secrets
import socket
import struct
import sys
import time
import warnings
from prepare_sd import safe_path
from ftp_fixtures import BLOCK
from ftp_read_client import CheckFailed

SENTINEL=BLOCK[:513]
def prepare(root,host,export_root="sd:/ftp/"):
    if root.is_symlink() or host.is_symlink():raise ValueError('Symlink destination')
    root=root.resolve(strict=True)
    if root==Path(root.anchor) or root==Path.home() or not safe_path(root,'luma/payloads').is_dir() :raise ValueError('Select SD root')
    host=host.absolute()
    if any(p.is_symlink() for p in (host,*host.parents)) or host.exists() or not host.parent.is_dir():raise ValueError('Host directory must be new')
    from export_root import directory
    export=directory(root,export_root)
    if not export.is_dir():raise ValueError('Export directory must already exist')
    name='ftp-fixtures-'+secrets.token_hex(6);dest=export/name
    dest.mkdir();host.mkdir()
    with (dest/'sentinel.bin').open('xb') as f:
        if f.write(SENTINEL)!=len(SENTINEL):raise OSError('Short fixture write')
        f.flush();os.fsync(f.fileno())
    if (dest/'sentinel.bin').read_bytes()!=SENTINEL:raise OSError('Fixture readback')
    m={'schema':'firmftp-fixtures-v1','directory':name,'sentinel_sha256':hashlib.sha256(SENTINEL).hexdigest()}
    with (host/'manifest.json').open('x') as f:json.dump(m,f,indent=2);f.write('\n')
    return m

def read_manifest(path):
    if path.is_symlink() or path.stat().st_size>4096:raise ValueError('Invalid manifest')
    m=json.loads(path.read_text())
    if not isinstance(m,dict) or m.get('schema') not in ('firmftp-fixtures-v1','firmftp-m5-fixtures-v1') or not re.fullmatch('(?:ftp|m5)-fixtures-[0-9a-f]{12}',m.get('directory','')) or m.get('sentinel_sha256')!=hashlib.sha256(SENTINEL).hexdigest():raise ValueError('Invalid manifest')
    return m

class Pattern:
    def __init__(self,size):self.remaining=size;self.digest=hashlib.sha256();self.count=0
    def read(self,n):
        n=min(n,self.remaining,len(BLOCK));data=BLOCK[:n];self.remaining-=n;self.count+=n;self.digest.update(data);return data

def check(host,port,user,password,m,unlock=None,require_locked=True,*,soak_seconds=0,recover=None,readback_only=False):
    report={'test_id':'LOG-ROTATE-001','result':'FAIL','checks':{},'files':[],'transfer_attempts':[],
            'mode':'readback_only' if readback_only else 'roundtrips',
            'refusal_codes':[],'client':'Python ftplib','elapsed_seconds':0}
    start=time.monotonic();stage='connect';directory='/'+m['directory']+'/'
    def connect():
        f=ftplib.FTP();f.connect(host,port,timeout=30)
        try:f.login(user,password)
        except BaseException:f.close();raise
        return f
    def retrieve(f,name,expected_size,expected_hash,attempt=None):
        h=hashlib.sha256();count=0;started=time.monotonic()
        def receive(b):
            nonlocal count
            count+=len(b);h.update(b)
            if attempt is not None:attempt['download_received']=count
            if count>expected_size or time.monotonic()-started>1800:raise CheckFailed('Size/deadline mismatch')
        f.retrbinary('RETR '+directory+name,receive,65536)
        if count!=expected_size or h.hexdigest()!=expected_hash:raise CheckFailed('Hash mismatch')
        return round(time.monotonic()-started,3)
    def refused(f,name):
        try:f.storbinary('STOR '+name,io.BytesIO(b'disposable overwrite probe'))
        except ftplib.error_perm as e:
            code=str(e)[:3]
            report['refusal_codes'].append({'stage':stage,'code':code if code.isdigit() else 'invalid'})
            if code!='550':raise CheckFailed('Wrong refusal')
        else:raise CheckFailed('Upload unexpectedly accepted')
    def transfer(name,size,upload=True):
        # Each worker owns its entry. Keep completed upload evidence even if
        # the following download/QUIT fails. Never record exception text,
        # server reply text, addresses, credentials or arbitrary remote paths.
        attempt={'path':name,'bytes':size,'phase':'connect','upload_sent':0,'download_received':0}
        report['transfer_attempts'].append(attempt);f=None
        try:
            f=connect()
            source=Pattern(size);last=t=time.monotonic()
            def progress(b):
                nonlocal last
                attempt['upload_sent']=source.count
                if not source.remaining:attempt['phase']='upload_completion'
                now=time.monotonic()
                if now-t>1800:raise CheckFailed('Transfer deadline')
                if now-last>=30:
                    print(f'{name}: {source.count} bytes sent; completion pending',flush=True);last=now
            result={'path':name,'bytes':size}
            if upload:
                attempt['phase']='upload'
                response=f.storbinary('STOR '+directory+name,source,65536,progress)
                if not response.startswith('226') or source.remaining:raise CheckFailed('Incomplete upload')
                attempt['upload_completed']=True
                result['upload_seconds']=attempt['upload_seconds']=round(time.monotonic()-t,3)
                print(f'{name}: upload completion 226, {size} bytes',flush=True)
            else:
                while source.remaining:source.read(65536)
            result['sha256']=source.digest.hexdigest()
            attempt['phase']='download'
            result['download_seconds']=retrieve(f,name,size,result['sha256'],attempt)
            attempt['download_verified']=True;attempt['phase']='quit';f.quit()
            attempt['phase']='complete'
            print(f'{name}: '+('upload/download' if upload else 'download')+f' SHA-256 PASS, {size} bytes',flush=True)
            return result
        except (OSError,EOFError,ftplib.Error,CheckFailed,ValueError) as e:
            attempt['failure']=type(e).__name__
            if isinstance(e,ftplib.Error) and re.match(r'^[0-9]{3}(?:[ -]|$)',str(e)):
                attempt['reply_code']=str(e)[:3]
            raise
        finally:
            if f is not None:f.close()
    try:
        if readback_only:
            if soak_seconds or recover is not None:raise CheckFailed('Readback cannot request writes or recovery')
            stage='existing_readbacks'
            # Check the previously failed large-file leg first. No STOR, local
            # unlock, cleanup, or other remote mutation in this mode.
            for name,size in (('large32.bin',32*1024*1024),('concurrent.bin',1024*1024+17),
                              ('empty.bin',0),('small.bin',31),('unaligned file.bin',1025),('sentinel.bin',513)):
                report['files'].append(transfer(name,size,upload=False))
            report['checks']['existing_readbacks']='PASS';report['result']='PASS'
            return report
        stage='locked_authorization'
        if require_locked:
            with connect() as f:refused(f,directory+'locked.bin');f.quit()
            report['checks']['locked_authorization']='PASS'
            if unlock is None:raise CheckFailed('Local unlock required')
            unlock()
        stage='reserved_names_and_sentinel'
        with connect() as f:
            # Probe only a reserved temporary name in the disposable directory.
            refused(f,directory+'F0000001.TMP')
            retrieve(f,'sentinel.bin',len(SENTINEL),m['sentinel_sha256']);f.quit()
        report['checks']['reserved_names_and_sentinel']='PASS'
        stage='roundtrips'
        for name,size in (('empty.bin',0),('small.bin',31),('unaligned file.bin',1025)):
            report['files'].append(transfer(name,size))
        jobs=[]
        with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
            jobs=[pool.submit(transfer,'large32.bin',32*1024*1024),pool.submit(transfer,'concurrent.bin',1024*1024+17)]
            for done in concurrent.futures.as_completed(jobs):report['files'].append(done.result())
        report['checks']['concurrent_roundtrips']='PASS'
        for kind in ('abort','control_loss','reset'):
            stage=kind
            f=connect();d=None
            try:
                f.voidcmd('TYPE I');d=f.transfercmd('STOR '+directory+kind+'.bin');d.sendall(BLOCK)
                if kind=='abort':
                    f.putcmd('ABOR')
                    if not f.getline().startswith('426') or not f.getline().startswith('226'):raise CheckFailed('ABOR replies')
                    f.voidcmd('NOOP')
                elif kind=='control_loss':f.close()
                else:d.setsockopt(socket.SOL_SOCKET,socket.SO_LINGER,struct.pack('ii',1,0))
            finally:
                if d:d.close()
                f.close()
            time.sleep(1)
            with connect() as f:
                f.voidcmd('TYPE I')
                try:f.size(directory+kind+'.bin')
                except ftplib.error_perm as e:
                    if not str(e).startswith('550'):raise
                else:raise CheckFailed('Interrupted upload published')
                retrieve(f,'sentinel.bin',len(SENTINEL),m['sentinel_sha256']);f.quit()
            report['checks'][kind]='PASS'
        stage='connection_churn'
        for _ in range(24):
            with connect() as f:
                f.voidcmd('NOOP');f.sendcmd('EPSV');f.quit()
        report['checks']['connection_churn']='PASS'
        stage='malformed_control'
        with connect() as f:
            f.putcmd('NOOP\x00')
            try:f.getresp()
            except ftplib.error_perm as e:
                if not str(e).startswith('500'):raise
            else:raise CheckFailed('Malformed command accepted')
        with connect() as f:f.voidcmd('NOOP');f.quit()
        report['checks']['malformed_control']='PASS'
        if not 0<=soak_seconds<=1800:raise CheckFailed('Invalid soak duration')
        if soak_seconds:
            stage='mixed_soak';began=time.monotonic();rounds=0
            large=next(x for x in report['files'] if x['path']=='large32.bin')
            while time.monotonic()-began<soak_seconds:
                if rounds>=60:raise CheckFailed('Soak file bound reached')
                iteration=time.monotonic()
                report['files'].append(transfer('soak-%02d.bin'%rounds,512*1024+17))
                with connect() as f:
                    retrieve(f,'large32.bin',large['bytes'],large['sha256']);f.quit()
                rounds+=1
                # Bound persistent storage to 60 small files (<31 MiB). Slower
                # transfers extend a cycle; never shorten the requested soak.
                wait=min(30-(time.monotonic()-iteration),soak_seconds-(time.monotonic()-began))
                if wait>0:time.sleep(wait)
            report['soak']={'seconds':round(time.monotonic()-began,3),'rounds':rounds}
            report['checks']['mixed_soak']='PASS'
        if recover is not None:
            stage='ap_recovery';old=connect();data=None
            try:
                old.voidcmd('TYPE I');data=old.transfercmd('STOR '+directory+'ap-interrupted.bin');data.sendall(BLOCK)
                # Operator interrupts AP, waits for RESCAN WAIT or RADIO RESCAN, restores AP
                # and confirms FTP SERVING. A changed DHCP address stays private.
                replacement=recover()
                if replacement:host=str(ipaddress.IPv4Address(replacement))
                try:old.voidcmd('NOOP')
                except (OSError,EOFError,ftplib.Error):pass
                else:raise CheckFailed('Old session survived recovery')
            finally:
                if data:data.close()
                old.close()
            with connect() as f:
                refused(f,directory+'recovery-locked.bin')
                try:f.size(directory+'ap-interrupted.bin')
                except ftplib.error_perm as e:
                    if not str(e).startswith('550'):raise
                else:raise CheckFailed('Interrupted AP upload published')
                f.quit()
            if unlock is None:raise CheckFailed('Local re-unlock required')
            unlock()
            report['files'].append(transfer('recovery.bin',1024*1024+17))
            with connect() as f:
                    retrieve(f,'sentinel.bin',len(SENTINEL),m['sentinel_sha256']);f.quit()
            report['checks']['ap_recovery']='PASS'
        report['result']='PASS' 
    except (OSError,EOFError,ftplib.Error,CheckFailed,ValueError,KeyboardInterrupt) as e:
        report['failure']=type(e).__name__;report['failed_stage']=stage
        if isinstance(e,CheckFailed) and str(e)=='Wrong refusal':report['reason']='Expected 550 refusal; check displayed build ID against the test request' 
    finally:
        report['elapsed_seconds']=round(time.monotonic()-start,3)
    return report

def main():
    p=argparse.ArgumentParser(description=__doc__);subs=p.add_subparsers(dest='command',required=True)
    prep=subs.add_parser('prepare');prep.add_argument('--sd-root',type=Path,required=True);prep.add_argument('--host-dir',type=Path,required=True);prep.add_argument('--export-root',default='sd:/ftp/',help='Configured SD export directory; must already exist')
    run=subs.add_parser('run');run.add_argument('--manifest',type=Path,required=True);run.add_argument('--report',type=Path,required=True);run.add_argument('--port',type=int,default=2121)
    run.add_argument('--soak-seconds',type=int,choices=range(0,1801),metavar='0..1800',default=0)
    run.add_argument('--recover',action='store_true',help='Include operator-controlled AP-loss/recovery and another local unlock')
    run.add_argument('--readback-only',action='store_true',help='Only download and hash existing fixtures; no uploads or local unlock')
    run.add_argument('--capture',type=Path,help='Capture TCP to/from console with tcpdump (macOS); NEW directory under local/, contains secrets')
    run.add_argument('--capture-interface',help='Override automatically selected route interface, e.g. en0')
    a=p.parse_args()
    try:
        if a.command=='prepare':
            m=prepare(a.sd_root,a.host_dir,a.export_root);print('Prepared '+a.export_root+m['directory']+'/; set allow_writes=1 in sd:/3ds/firmftp/firmftp.ini. Credentials are preserved.');return
        if a.readback_only and (a.recover or a.soak_seconds):raise ValueError('Incompatible readback options')
        if a.capture_interface and not a.capture:raise ValueError('Capture interface needs --capture')
        m=read_manifest(a.manifest)
        if a.report.exists() or a.report.is_symlink() or not a.report.parent.is_dir():raise ValueError('Use a new report')
        if not sys.stdin.isatty():raise ValueError('Use a local terminal')
        with warnings.catch_warnings():
            warnings.simplefilter('error',getpass.GetPassWarning)
            host=str(ipaddress.IPv4Address(getpass.getpass('Console IPv4 (hidden): ')))
            user=getpass.getpass('FTP username (hidden): ');password=getpass.getpass('FTP password (hidden): ')
        print('Wait for FTP SERVING with Writes: LOCKED. '+('Keep writes locked for this readback.' if a.readback_only else 'Do not press X yet.'),flush=True)
        def unlock():input('Locked upload refused. Press X on the console; confirm Writes: ON, then press Enter here. ')
        def recover():
            input('Partial upload is open. Interrupt the configured AP/network until the console shows SEEKING NETWORK or RADIO RESCAN, then restore it. Wait for FTP SERVING / LOCKED and press Enter here. Never power off the console. ')
            return getpass.getpass('Current console IPv4 (hidden; blank if unchanged): ')
        capture=nullcontext()
        if a.capture:
            from ftp_capture import Capture
            capture=Capture(host,a.capture,a.capture_interface)
        # Save client results even if capture shutdown fails; neither failed
        # capture nor failed transfer may become a successful command exit.
        with capture:
            report=check(host,a.port,user,password,m,unlock,soak_seconds=a.soak_seconds,recover=recover if a.recover else None,readback_only=a.readback_only)
            with a.report.open('x') as f:json.dump(report,f,indent=2);f.write('\n')
        print(report['result']+'. Logging is automatic when enabled. Press B to stop service, then START for safe shutdown.')
        if report['result']!='PASS':raise SystemExit(1)
    except (OSError,ValueError,getpass.GetPassWarning):p.exit(1,'Setup failed; check explicit destinations, manifest and private input. No secrets printed.\n')
if __name__=='__main__':main()
