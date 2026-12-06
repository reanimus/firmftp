#!/usr/bin/env python3
"""Two-phase direct-upload test across a safe console shutdown and cold launch."""
import argparse
import ftplib
import hashlib
import io
import json
from pathlib import Path
from client_support import prompt_credentials, report_file, save_report, run_cli
import re
import socket
import struct
import time
import uuid

PAYLOAD=bytes(range(256))*1024+b'resumed-after-boot'
PREFIX=65537


def run(host,port,user,password,previous=None):
    result={'test_id':'UPLOAD-RESUME-001','phase':'resume' if previous else 'prepare','result':'FAIL'}
    directory=previous.get('directory','') if previous else 'firmftp-resume-'+uuid.uuid4().hex[:12]
    if not re.fullmatch(r'firmftp-resume-[0-9a-f]{12}',directory):raise ValueError('Invalid test directory')
    if previous and (previous.get('test_id')!='UPLOAD-RESUME-001' or previous.get('phase')!='prepare' or previous.get('result')!='PASS'):raise ValueError('A successful prepare report is required')
    result['directory']=directory;path=directory+'/resume.bin';stage='connect';started=time.monotonic()
    def connect():
        f=ftplib.FTP();f.connect(host,port,timeout=60);f.login(user,password);f.voidcmd('TYPE I');return f
    try:
        if not previous:
            with connect() as f:
                f.mkd(directory);stage='interrupt upload'
                d=f.transfercmd('STOR '+path)
                try:
                    d.sendall(PAYLOAD[:PREFIX])
                    # The server never receives data EOF, so it cannot publish a
                    # successful staged upload. Allow accepted data to progress.
                    time.sleep(1)
                    f.close()
                    d.setsockopt(socket.SOL_SOCKET,socket.SO_LINGER,struct.pack('ii',1,0))
                finally:d.close()
        with connect() as f:
            stage='read retained prefix';deadline=time.monotonic()+15
            while True:
                try:
                    prefix=bytearray();f.retrbinary('RETR '+path,prefix.extend);break
                except ftplib.error_temp:
                    if time.monotonic()>=deadline:raise
                    time.sleep(.05)
            if not 0<len(prefix)<=PREFIX or prefix!=PAYLOAD[:len(prefix)]:raise RuntimeError('Invalid retained prefix')
            if previous and (len(prefix)!=previous.get('retained_bytes') or hashlib.sha256(prefix).hexdigest()!=previous.get('prefix_sha256')):raise RuntimeError('Prefix changed across reboot')
            result['retained_bytes']=len(prefix);result['prefix_sha256']=hashlib.sha256(prefix).hexdigest()
            if previous:
                stage='resume upload';f.voidcmd('TYPE I');offset=f.size(path)
                if offset!=len(prefix):raise RuntimeError('SIZE mismatch')
                f.storbinary('STOR '+path,io.BytesIO(PAYLOAD[offset:]),rest=offset)
                out=bytearray();f.retrbinary('RETR '+path,out.extend)
                if out!=PAYLOAD:raise RuntimeError('Resumed file hash mismatch')
                result['bytes']=len(out);result['sha256']=hashlib.sha256(out).hexdigest()
                f.delete(path);f.rmd(directory)
            f.quit()
        result['result']='PASS'
    except Exception as exc:
        result['failed_stage']=stage;result['exception_type']=type(exc).__name__
        result['recovery']='Use START; retain the test directory for inspection.'
    result['elapsed_seconds']=round(time.monotonic()-started,3)
    return result


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--resume-from',type=Path,help='Successful prepare report; omit for phase one')
    p.add_argument('--port',type=int,default=21);p.add_argument('--report',type=Path,required=True)
    a=p.parse_args()
    if not 1 <= a.port <= 65535:
        p.error('Port must be 1..65535')
    if a.report.exists():p.error('Choose a fresh report destination')
    previous=json.loads(a.resume_from.read_text()) if a.resume_from else None
    with report_file(a.report) as output:
        host, user, password = prompt_credentials()
        input('With upload_mode=direct, select Allow changes on the Connect tab, then Return: ')
        result = run(host, a.port, user, password, previous)
        save_report(output, result)
    print(result['result']+'; report saved. Choose Server > Power off for safe shutdown.')
    if result['result']=='PASS' and not previous:print('Cold-launch the same payload, then run --resume-from with this prepare report.')
    return 0 if result['result']=='PASS' else 1

if __name__=='__main__':raise SystemExit(run_cli(main))
