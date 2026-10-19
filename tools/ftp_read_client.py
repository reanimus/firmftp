#!/usr/bin/env python3
"""Read-only hardware FTP checks, including parallel downloads and curl.
Prompts locally for address/credentials; report excludes them. No upload, delete,
rename or network mutation. Uses a locally generated fixture manifest.
"""
import argparse
import concurrent.futures
import ftplib
import getpass
import hashlib
import ipaddress
import platform
import json
import re
import shutil
import socket
import subprocess
import sys
import time
from pathlib import Path
from urllib.parse import quote
import warnings

class CheckFailed(Exception):pass

def read_manifest(path):
    if path.is_symlink() or path.stat().st_size>65536: raise ValueError('Invalid fixture manifest')
    m=json.loads(path.read_text())
    if not isinstance(m,dict): raise ValueError('Invalid fixture manifest')
    if m.get('schema') not in ('firmftp-read-fixtures-v1','firmftp-m4-fixtures-v1') or not re.fullmatch(r'(?:ftp-read|m4)-fixtures-[0-9a-f]{12}',m.get('directory','')) or not isinstance(m.get('files'),list) or len(m['files'])>140:
        raise ValueError('Invalid fixture manifest')
    seen=set()
    for f in m['files']:
        if not isinstance(f,dict): raise ValueError('Invalid fixture entry')
        name=f.get('path','')
        if not re.fullmatch(r'[A-Za-z0-9 /_.-]{1,200}',name) or name.startswith('/') or any(p in ('','..','.') for p in name.split('/')) or name in seen or type(f.get('bytes')) is not int or not 0<=f['bytes']<=32*1024*1024 or not re.fullmatch('[0-9a-f]{64}',f.get('sha256','')):
            raise ValueError('Invalid fixture entry')
        seen.add(name)
    if sum(f['bytes'] for f in m['files'])>35*1024*1024: raise ValueError('Fixture set exceeds byte budget')
    if not {'empty.bin','small.bin','unaligned file.bin','large32.bin','concurrent.bin'}<=seen: raise ValueError('Missing required fixtures')
    return m

def mtu_probe(host):
    """Three full1500-byte IPv4 echo attempts; never capture private output."""
    program=shutil.which('ping')
    if not program:return 'UNAVAILABLE'
    system=platform.system()
    if system=='Darwin':args=['-n','-c','3','-W','1000','-D','-s','1472']
    elif system=='Linux':args=['-n','-c','3','-W','1','-M','do','-s','1472']
    elif system=='Windows':args=['-n','3','-w','1000','-f','-l','1472']
    else:return 'UNSUPPORTED_HOST'
    try:
        r=subprocess.run([program,*args,host],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,timeout=12)
        return 'PASS' if r.returncode==0 else 'FAIL'
    except (OSError,subprocess.TimeoutExpired):return 'ERROR'

def check(host,port,user,password,m,timeout=1800,test_id="FTP-READ-001"):
    report={'test_id':test_id,'result':'FAIL','files':[],'checks':{},'client':'Python ftplib and system curl','elapsed_seconds':0,'transfer_progress':{}}
    start=time.monotonic();directory=m['directory'];entries={f['path']:f for f in m['files']}
    def connect(login=True):
        f=ftplib.FTP();f.connect(host,port,timeout=30)
        try:
            if login:f.login(user,password)
        except BaseException:f.close();raise
        return f
    def download(f,name):
        h=hashlib.sha256();count=0;t=time.monotonic();last_progress=t
        progress={"received_bytes":0,"seconds":0,"sha256_verified":False}
        report["transfer_progress"][name]=progress
        def receive(b):
            nonlocal count,last_progress
            count+=len(b);h.update(b)
            now=time.monotonic();elapsed=now-t
            progress.update(received_bytes=count,seconds=round(elapsed,3))
            if now-last_progress>=30:
                print(f"{name}: {count/1048576:.2f} MiB received, {count/max(elapsed,0.001)/1024:.1f} KiB/s; hash pending",flush=True)
                last_progress=now
            if elapsed>timeout:raise CheckFailed('Transfer deadline')
        f.retrbinary('RETR /'+directory+'/'+name,receive,65536)
        expected=entries[name]
        if count!=expected['bytes'] or h.hexdigest()!=expected['sha256']:raise CheckFailed('File integrity mismatch')
        elapsed=time.monotonic()-t;progress.update(seconds=round(elapsed,3),sha256_verified=True)
        print(f"{name}: SHA-256 PASS, {count} bytes, {count/max(elapsed,0.001)/1024:.1f} KiB/s",flush=True)
        return {'path':name,'bytes':count,'sha256':h.hexdigest(),'seconds':round(elapsed,3)}
    try:
        if test_id in ('M4-003','M4-004','M4-005'):
            report['checks']['full_mtu_icmp']=mtu_probe(host)
            if report['checks']['full_mtu_icmp']!='PASS':raise CheckFailed('Full-size ICMP failed')
            print('Full 1500-byte IPv4 ICMP: PASS',flush=True)
        with connect(False) as f:
            for cmd in ('PASV','EPSV','LIST','RETR /'+directory+'/small.bin'):
                try:f.sendcmd(cmd)
                except ftplib.error_perm as e:
                    if not str(e).startswith('530'):raise CheckFailed('Unexpected unauthenticated response')
                else:raise CheckFailed('Unauthenticated command accepted')
        report['checks']['unauthenticated']='PASS'
        with connect() as f:
            f.cwd('/'+directory);names=f.nlst()
            if not all(x in names for x in ('empty.bin','small.bin','unaligned file.bin','large32.bin')):raise CheckFailed('Incomplete listing')
            rows=[];f.retrlines('LIST',rows.append)
            if not any('unaligned file.bin' in x for x in rows):raise CheckFailed('LIST name missing')
            f.cwd('many entries')
            if len(f.nlst())!=128:raise CheckFailed('Directory entry count')
            f.cwd('/');f.voidcmd('TYPE I')
            for path in ('../3ds/firmftp/m3-psk.txt','/../3ds/firmftp/m4.ini','sdmc:/3ds/firmftp/m4.ini','/.. /3ds/firmftp/m4.ini','/..\\3ds/firmftp/m4.ini'):
                try:f.sendcmd('SIZE '+path)
                except ftplib.error_perm as e:
                    if not str(e).startswith('550'):raise CheckFailed('Unexpected path refusal')
                else:raise CheckFailed('Outside-root access accepted')
            for name in ('empty.bin','small.bin','unaligned file.bin'):
                report['files'].append(download(f,name))
            # Ordinary FTP ABOR on the control byte stream; no Telnet urgent data.
            f.voidcmd('TYPE I')
            with f.transfercmd('RETR /'+directory+'/large32.bin') as sock:
                sock.recv(1024);f.putcmd('ABOR')
                try:f.getresp()
                except ftplib.error_temp as e:
                    if not str(e).startswith('426'):raise
                else:raise CheckFailed('ABOR missing426')
                if not f.getresp().startswith('226'):raise CheckFailed('ABOR missing226')
            f.voidcmd('NOOP');f.quit()
        report['checks'].update(listings='PASS',confinement='PASS',abort='PASS')
        def parallel(name):
            with connect() as f:
                result=download(f,name);f.quit();return result
        jobs=[]
        try:
            with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
                jobs=[pool.submit(parallel,name) for name in ('large32.bin','concurrent.bin')]
                for done in concurrent.futures.as_completed(jobs):done.result()
        finally:
            # Executor teardown has joined both workers even on interruption.
            # Keep each completed file regardless of which future raised first.
            for done in jobs:
                if done.cancelled():continue
                try:result=done.result()
                except (OSError,ftplib.Error,CheckFailed,ValueError,KeyboardInterrupt):continue
                report['files'].append(result)
        report['checks']['concurrent_downloads']='PASS'
        f=connect()
        try:
            f.voidcmd('TYPE I')
            with f.transfercmd('RETR /'+directory+'/large32.bin') as sock:
                sock.recv(1024);f.close()
        finally:f.close()
        time.sleep(1)
        with connect() as f:download(f,'small.bin');f.quit()
        report['checks']['control_loss_reconnect']='PASS'
        curl=shutil.which('curl')
        if not curl:raise CheckFailed('curl not available; independent client check not run')
        def escaped(v):return v.replace('\\','\\\\').replace('"','\\"')
        cfg='user = "'+escaped(user+':'+password)+'"\n'
        url='ftp://'+host+':'+str(port)+'/'+quote(directory+'/unaligned file.bin')
        # Credentials go through stdin, never argv/history or the public report.
        p=subprocess.run([curl,'--config','-','--silent','--show-error','--fail','--max-time','120',url],input=cfg.encode(),stdout=subprocess.PIPE,stderr=subprocess.PIPE)
        if p.returncode or hashlib.sha256(p.stdout).hexdigest()!=entries['unaligned file.bin']['sha256']:raise CheckFailed('Independent curl download failed')
        listing_url='ftp://'+host+':'+str(port)+'/'+quote(directory+'/many entries/')
        listing=subprocess.run([curl,'--config','-','--silent','--show-error','--fail','--list-only','--max-time','120',listing_url],input=cfg.encode(),stdout=subprocess.PIPE,stderr=subprocess.PIPE)
        if listing.returncode or len(listing.stdout.splitlines())!=128: raise CheckFailed('Independent curl listing failed')
        report['checks']['curl_listing']='PASS'
        version=subprocess.check_output([curl,'--version'],text=True).splitlines()[0]
        report['checks']['curl_epsv_download']='PASS';report['curl_version']=version
        report['result']='PASS'
    except (OSError,ftplib.Error,CheckFailed,ValueError,KeyboardInterrupt) as e:
        # Do not serialize server replies/OS exceptions: they may include names,
        # addresses or credentials. Bounded categories suffice for first handoff.
        report['failure']=type(e).__name__
    report['elapsed_seconds']=round(time.monotonic()-start,3)
    return report

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--manifest',type=Path,required=True);p.add_argument('--report',type=Path,required=True);p.add_argument('--port',type=int,default=2121);p.add_argument('--test-id',default='FTP-READ-001',choices=('FTP-READ-001','M4-001','M4-002','M4-003','M4-004','M4-005'));a=p.parse_args()
    try:
        m=read_manifest(a.manifest)
        if a.report.exists() or a.report.is_symlink() or not a.report.parent.is_dir():raise ValueError('Report must be a new file inside an existing directory')
        if not sys.stdin.isatty():raise ValueError('Use a local terminal for private prompts')
        with warnings.catch_warnings():
            warnings.simplefilter('error',getpass.GetPassWarning)
            host=str(ipaddress.IPv4Address(getpass.getpass('Console IPv4 (hidden, omitted from report): ')))
            user=getpass.getpass('FTP username (hidden): ');password=getpass.getpass('FTP password (hidden): ')
        if any(ord(c)<32 or ord(c)>126 for c in user+password) or ':' in user:raise ValueError('Invalid credential input')
        print('Checking read-only FTP, concurrency and 32 MiB integrity; leave the console serving until completion.',flush=True)
        report=check(host,a.port,user,password,m,test_id=a.test_id)
        with a.report.open('x') as f:json.dump(report,f,indent=2);f.write('\n')
        print(report['result']+'. Report saved. Logging is automatic when enabled. Press B, then START for safe shutdown.')
        if report['result']!='PASS':raise SystemExit(1)
    except (OSError,ValueError,getpass.GetPassWarning):p.exit(1,'Client setup failed; check paths, manifest and private input. No secrets printed.\n')
if __name__=='__main__':main()
