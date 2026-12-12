#!/usr/bin/env python3
"""Check MFMT and long UTF-8 paths inside one new disposable FTP directory."""
import argparse
import ftplib
import hashlib
import io
import re
from pathlib import Path
from client_support import prompt_credentials, report_file, save_report, run_cli
import time
import uuid


def check(host, port, user, password, *, full_fat_name=True):
    report={'test_id':'CLIENT-COMPAT-002','result':'FAIL','checks':{},'files':[]}
    root='firmftp-compat2-'+uuid.uuid4().hex[:12]
    report['directory']=root
    payload=bytes(range(256))*16+b'long-path-check'
    started=time.monotonic();stage='connect'
    try:
        with ftplib.FTP() as f:
            f.connect(host,port,timeout=60)
            stage='login';f.login(user,password)
            stage='feature discovery'
            if ' MFMT' not in f.sendcmd('FEAT'):raise RuntimeError('Missing MFMT')
            stage='create test directory'
            f.mkd(root)
            def roundtrip(name):
                f.storbinary('STOR '+name,io.BytesIO(payload))
                answer=f.sendcmd('MFMT 20240229235959.125 '+name)
                if answer!='213 Modify=20240229235958; /'+name:raise RuntimeError('MFMT timestamp mismatch')
                if f.sendcmd('MDTM '+name)!='213 20240229235958':raise RuntimeError('MDTM mismatch')
                if 'modify=20240229235958;' not in f.sendcmd('MLST '+name):raise RuntimeError('MLST mismatch')
                out=bytearray();f.retrbinary('RETR '+name,out.extend)
                if out!=payload:raise RuntimeError('File hash mismatch')
                parent,leaf=name.rsplit('/',1)
                if dict(f.mlsd(parent))[leaf].get('modify')!='20240229235958':raise RuntimeError('MLSD mismatch')
                report['files'].append({'path_bytes':len(('/'+name).encode()),'leaf_utf8_bytes':len(leaf.encode()),'bytes':len(out),'sha256':hashlib.sha256(out).hexdigest()})
                f.delete(name)
            stage='MFMT and UTF-8';roundtrip(root+'/café 日本語 😀.bin');report['checks'][stage]='PASS'
            stage='long paths';parts=[root]+['level-'+str(i)+'-'+'x'*160 for i in range(4)]
            for n in range(2,len(parts)+1):f.mkd('/'.join(parts[:n]))
            directory='/'.join(parts)
            leaf='é'*100+'.bin';roundtrip(directory+'/'+leaf)
            f.cwd('/'+directory)
            if f.pwd()!='/'+directory:raise RuntimeError('Long PWD mismatch')
            f.cwd('/')
            for n in range(len(parts),1,-1):f.rmd('/'.join(parts[:n]))
            report['checks'][stage]='PASS'
            if full_fat_name:
                stage='255 UTF-16 units';roundtrip(root+'/'+'日'*255);report['checks'][stage]='PASS'
            stage='invalid timestamp preserves contents';name=root+'/unchanged.bin'
            f.storbinary('STOR '+name,io.BytesIO(payload))
            try:f.sendcmd('MFMT 20230229235958 '+name)
            except ftplib.error_perm as exc:
                if not str(exc).startswith('501'):raise
            else:raise RuntimeError('Invalid calendar accepted')
            out=bytearray();f.retrbinary('RETR '+name,out.extend)
            if out!=payload:raise RuntimeError('Rejected operation changed contents')
            f.delete(name);report['checks'][stage]='PASS'
            f.rmd(root);f.quit();report['result']='PASS'
    except Exception as exc:
        report['failed_stage']=stage;report['exception_type']=type(exc).__name__
        # Server text may contain private paths or other reflected input. Keep
        # only the protocol code, not the exception/reply string.
        if isinstance(exc,ftplib.Error):
            code=str(exc)[:3]
            if len(code)==3 and all('0'<=c<='9' for c in code):
                report['ftp_reply_code']=int(code)
            detail=re.fullmatch(r'[45][0-9]{2} Filesystem failure(?:: [A-Za-z. ]{1,64})? \(operation ([0-9]{1,3}), result (-?[0-9]{1,10})\)',str(exc))
            if detail:
                report['filesystem_operation']=int(detail[1])
                report['filesystem_result']=int(detail[2])
        report['recovery']='Use START and retain the disposable directory for inspection.'
    report['elapsed_seconds']=round(time.monotonic()-started,3)
    return report


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--port',type=int,default=21);p.add_argument('--report',type=Path,required=True)
    a=p.parse_args()
    if not 1 <= a.port <= 65535:
        p.error('Port must be 1..65535')
    if a.report.exists():p.error('Choose a fresh report destination')
    with report_file(a.report) as output:
        host, user, password = prompt_credentials()
        input('Select Allow changes on the Connect tab, then Return: ')
        result = check(host, a.port, user, password)
        save_report(output, result)
    detail=''
    if result['result']=='FAIL':
        detail=' at '+result['failed_stage']
        if 'ftp_reply_code' in result:detail+=' (FTP '+str(result['ftp_reply_code'])+')'
        if 'filesystem_result' in result:detail+='; filesystem result '+str(result['filesystem_result'])
    print(result['result']+detail+'; report saved. Choose Server > Power off for safe shutdown.')
    return 0 if result['result']=='PASS' else 1

if __name__=='__main__':raise SystemExit(run_cli(main))
