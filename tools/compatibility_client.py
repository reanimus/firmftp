#!/usr/bin/env python3
"""Check resume, UTF-8 and metadata inside one new disposable FTP directory."""
import argparse
import datetime
import ftplib
import hashlib
import io
from pathlib import Path
from client_support import prompt_credentials, report_file, save_report, run_cli
import time
import uuid

def check(host,port,user,password):
    report={'test_id':'CLIENT-COMPAT-001','result':'FAIL','checks':{},'files':[]}
    directory='firmftp-compat-'+uuid.uuid4().hex[:12];report['directory']=directory
    payload=bytes(range(256))*64+b'nonaligned';leaf='café 日本語 😀.bin'
    name=directory+'/'+leaf;stage='connect';started=time.monotonic()
    try:
        with ftplib.FTP() as f:
            f.connect(host,port,timeout=60);f.login(user,password)
            stage='features';features=f.sendcmd('FEAT')
            for text in ('REST STREAM','MLST','MDTM','UTF8'):
                if text not in features:raise RuntimeError('Missing feature')
            f.sendcmd('OPTS UTF8 ON');report['checks'][stage]='PASS'
            stage='UTF-8 upload and metadata';f.mkd(directory)
            f.storbinary('STOR '+name,io.BytesIO(payload))
            if leaf not in f.nlst(directory):raise RuntimeError('Filename mismatch')
            facts=dict(f.mlsd(directory))[leaf]
            if facts.get('type')!='file' or facts.get('size')!=str(len(payload)):raise RuntimeError('Metadata mismatch')
            stamp=f.sendcmd('MDTM '+name)[4:];datetime.datetime.strptime(stamp,'%Y%m%d%H%M%S')
            if facts.get('modify')!=stamp or 'modify='+stamp+';' not in f.sendcmd('MLST '+name):raise RuntimeError('Time mismatch')
            report['timestamp_utc']=stamp
            report['clock_accuracy']='Not checked: raw RTC must be set to UTC independently.'
            report['checks'][stage]='PASS'
            stage='resumed downloads'
            for offset in (0,1,1023,1024,len(payload)):
                out=bytearray();f.retrbinary('RETR '+name,out.extend,rest=offset)
                if out!=payload[offset:]:raise RuntimeError('Resume hash mismatch')
            report['checks'][stage]='PASS'
            stage='resumed upload'
            f.storbinary('STOR '+name,io.BytesIO(b'completed tail'),rest=1025)
            expected=payload[:1025]+b'completed tail';out=bytearray();f.retrbinary('RETR '+name,out.extend)
            if out!=expected:raise RuntimeError('Upload resume mismatch')
            report['files'].append({'bytes':len(out),'sha256':hashlib.sha256(out).hexdigest()})
            report['checks'][stage]='PASS'
            stage='bounds and metadata options'
            try:f.storbinary('STOR '+name,io.BytesIO(b'bad'),rest=len(expected)+1)
            except ftplib.error_perm as exc:
                if not str(exc).startswith('554'):raise
            else:raise RuntimeError('Out-of-range restart accepted')
            out=bytearray();f.retrbinary('RETR '+name,out.extend)
            if out!=expected:raise RuntimeError('Rejected upload changed destination')
            f.sendcmd('OPTS MLST Size;')
            if dict(f.mlsd(directory))[leaf]!={'size':str(len(expected))}:raise RuntimeError('Fact selection mismatch')
            report['checks'][stage]='PASS'
            stage='rename and cleanup';f.rename(name,directory+'/renommé.bin');f.delete(directory+'/renommé.bin');f.rmd(directory)
            f.quit();report['checks'][stage]='PASS'
        report['result']='PASS'
    except Exception as exc:
        report['failed_stage']=stage;report['exception_type']=type(exc).__name__
        report['recovery']='Use START and retain the test directory for inspection.'
    report['elapsed_seconds']=round(time.monotonic()-started,3)
    return report

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--port',type=int,default=21);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    if not 1 <= a.port <= 65535:
        p.error('Port must be 1..65535')
    with report_file(a.report) as output:
        host, user, password = prompt_credentials()
        input('Select Allow changes on the Connect tab, then Return: ')
        result = check(host, a.port, user, password)
        save_report(output, result)
    print(result['result']+'; report saved. Choose Server > Power off for safe shutdown.')
    return 0 if result['result']=='PASS' else 1
if __name__=='__main__':raise SystemExit(run_cli(main))
