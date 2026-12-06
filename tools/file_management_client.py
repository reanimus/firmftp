#!/usr/bin/env python3
"""Focused FTP management test. Mutations stay in one newly created directory."""
import argparse
import ftplib
import hashlib
import io
from pathlib import Path
from client_support import prompt_credentials, report_file, save_report, run_cli
import time
import uuid

DATA=bytes(range(256))*4096 # 1 MiB; deterministic, disposable.

def check(host,port,user,password,unlock=None,native_locks=True):
    report={'test_id':'FILE-MGMT-001','result':'FAIL','checks':{},'files':[]}
    directory='firmftp-management-'+uuid.uuid4().hex[:12]
    report['directory']=directory
    def connect():
        f=ftplib.FTP();f.connect(host,port,timeout=30);f.login(user,password);return f
    def refused(f,command,codes=('550',)):
        try:f.sendcmd(command)
        except ftplib.Error as exc:
            if str(exc)[:3] in codes:return
            raise RuntimeError('Unexpected refusal code: '+str(exc)[:3]) from None
        raise RuntimeError('Operation unexpectedly accepted')
    def retrieve(f,name,expected):
        out=bytearray();f.retrbinary('RETR '+directory+'/'+name,out.extend)
        if out!=expected:raise RuntimeError('Readback integrity mismatch')
        report['files'].append({'name':name,'bytes':len(out),'sha256':hashlib.sha256(out).hexdigest()})
    started=time.monotonic();stage='locked authorization'
    try:
        if unlock:
            with connect() as f:
                for cmd in ('MKD','RMD','DELE','RNFR'):
                    refused(f,cmd+' '+directory)
                refused(f,'RNTO '+directory)
            report['checks']['locked_authorization']='PASS';unlock()
        stage='create and upload'
        with connect() as f:
            # An exclusive mkdir succeeds only for our new namespace. Never
            # adopt an existing directory, enumerate for cleanup, or recurse.
            f.mkd(directory);f.mkd(directory+'/nested')
            f.storbinary('STOR '+directory+'/original.bin',io.BytesIO(DATA))
            retrieve(f,'original.bin',DATA)
            report['checks']['create_and_upload']='PASS'
            stage='replacement'
            replacement=b'replacement\x00'+DATA[:1025]
            f.storbinary('STOR '+directory+'/original.bin',io.BytesIO(replacement))
            retrieve(f,'original.bin',replacement)
            f.storbinary('STOR '+directory+'/empty.bin',io.BytesIO(b'old'))
            f.storbinary('STOR '+directory+'/empty.bin',io.BytesIO(b''))
            retrieve(f,'empty.bin',b'')
            report['checks']['replacement']='PASS'
            stage='interrupted replacement'
            d=f.transfercmd('STOR '+directory+'/original.bin')
            try:
                d.sendall(DATA[:2049]);f.putcmd('ABOR')
                if not f.getline().startswith('426') or not f.getline().startswith('226'):
                    raise RuntimeError('Unexpected ABOR replies')
            finally:d.close()
            retrieve(f,'original.bin',replacement)
            report['checks']['interrupted_replacement']='PASS'
            stage='rename and type checks'
            f.rename(directory+'/original.bin',directory+'/nested/moved file.bin')
            f.rename(directory+'/nested',directory+'/renamed')
            retrieve(f,'renamed/moved file.bin',replacement)
            refused(f,'DELE '+directory+'/renamed')
            refused(f,'RMD '+directory+'/renamed')
            refused(f,'RMD '+directory+'/renamed/moved file.bin')
            f.sendcmd('RNFR '+directory+'/renamed/moved file.bin')
            refused(f,'RNTO '+directory+'/empty.bin')
            refused(f,'RNTO '+directory+'/stale.bin',('503',))
            f.sendcmd('RNFR '+directory+'/renamed');refused(f,'RNTO '+directory+'/renamed/loop')
            retrieve(f,'renamed/moved file.bin',replacement)
            report['checks']['rename_and_type_checks']='PASS'
            if native_locks:
                stage='open file and ancestor locks'
                # Keep a 4 MiB RETR backpressured so the file stays open.
                f.storbinary('STOR '+directory+'/locked.bin',io.BytesIO(DATA*4))
                data=f.transfercmd('RETR '+directory+'/locked.bin')
                try:
                    with connect() as g:
                        refused(g,'DELE '+directory+'/locked.bin',('450',))
                        g.sendcmd('RNFR '+directory)
                        refused(g,'RNTO '+directory+'-moved',('450',))
                    f.putcmd('ABOR')
                    if not f.getline().startswith('426') or not f.getline().startswith('226'):
                        raise RuntimeError('Unexpected read ABOR replies')
                finally:data.close()
                retrieve(f,'locked.bin',DATA*4);f.delete(directory+'/locked.bin')
                report['checks']['native_locks']='PASS'
            stage='delete and empty-directory removal'
            f.delete(directory+'/renamed/moved file.bin');f.rmd(directory+'/renamed')
            f.delete(directory+'/empty.bin');f.rmd(directory)
            f.voidcmd('NOOP');f.quit()
            report['checks']['delete_and_rmdir']='PASS'
        report['result']='PASS'
    except Exception as exc:
        # FTP replies and exception text may contain private names/credentials.
        report['failed_stage']=stage;report['exception_type']=type(exc).__name__
        report['recovery']='Use START; leave the disposable directory for inspection.'
    report['elapsed_seconds']=round(time.monotonic()-started,3)
    return report

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--port',type=int,default=21)
    p.add_argument('--report',type=Path,required=True)
    args=p.parse_args()
    if not 1 <= args.port <= 65535:
        p.error('Port must be 1..65535')
    with report_file(args.report) as output:
        host, user, password = prompt_credentials()
        def unlock():
            input('Locked checks passed. Select Allow changes on the Connect tab, then Return: ')
        report = check(host, args.port, user, password, unlock)
        save_report(output, report)
    print(report['result']+'; result saved. Choose Server > Power off for safe shutdown.')
    return 0 if report['result']=='PASS' else 1
if __name__=='__main__':raise SystemExit(run_cli(main))
