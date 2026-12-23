#!/usr/bin/env python3
"""Package only current verified code and host tests. No private SD content."""
import argparse
import difflib
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tarfile
import zipfile
from build import ROOT, FIRM_NAME, sha, source_files, source_identity
from verify_firm import verify

# Standalone bundle tools and their local imports; no dependency on a checkout.
BUNDLE_TOOLS = (
    'client_support.py', 'configure_wifi.py', 'setup_ftp.py', 'ftp_read_client.py',
    'ftp_fixtures.py', 'ftp_client.py', 'file_management_client.py',
    'compatibility_client.py', 'compatibility_extras_client.py',
    'upload_resume_client.py', 'ftp_interop_client.py', 'ftp_listing_client.py',
    'ftp_ascii_client.py', 'reliability_client.py', 'ftp_capture.py',
    'export_root.py', 'firmftp_config.py', 'prepare_sd.py', 'setup_auth.py',
    'wifi_config.py', 'memory_client.py', 'firmware.py', 'timezone_data.py',
    'throughput_client.py',
)

def checked_manifest(mode):
    out=ROOT/"build"/mode
    m=json.loads((out/"verified.json").read_text())
    digest,index=source_identity()
    if m["build_input_sha256"]!=digest: raise ValueError("Source changed: rebuild before packaging")
    tests=json.loads((ROOT/"build/host/verified.json").read_text())
    if tests["build_input_sha256"]!=digest: raise ValueError("Source changed: rerun make test-host")
    for name,h in m["artifacts"].items():
        if sha(out/name)!=h: raise ValueError("Artifact changed: "+name)
    verify(out/FIRM_NAME,out,require_timezone=True)
    return out,m

from hardware_request import request

def documentation_files():
    """Current guides and the reusable schema, never historical run records."""
    paths = sorted((ROOT/'docs').glob('*.md'))
    paths.extend(sorted((ROOT/'docs/screenshots').glob('*.png')))
    paths.append(ROOT/'tests/hardware/result-template.txt')
    if any(p.is_symlink() or not p.is_file() for p in paths):
        raise ValueError('Documentation/templates must be regular workspace files')
    return paths

def source_patch(paths):
    """Include removed build inputs, so a rename does not leave stale source files."""
    inputs={str(p.relative_to(ROOT)):p for p in paths}
    deleted=subprocess.run(['git','diff','--name-only','--diff-filter=D','-z','HEAD','--',
                            'source','include','tools','config','libraries','patches',
                            'tests/host','assets','licenses','.github','Makefile','dependencies.json',
                            'LICENSE.txt','AGENTS.md','.gitignore','.gitattributes','.gitmodules','.clang-format','.clang-format-ignore','README.md',
                            'arm9/Makefile','arm9/arm9.ld','arm9/arm9.specs',
                            'arm11/Makefile','arm11/arm11.ld','arm11/arm11.specs'],
                           cwd=ROOT,capture_output=True)
    if deleted.returncode==0:
        inputs.update((name,None) for name in deleted.stdout.decode().split('\0') if name)
    patch=[]
    for name,p in sorted(inputs.items()):
        old=subprocess.run(['git','show','HEAD:'+name],cwd=ROOT,capture_output=True)
        before=old.stdout.decode('utf-8',errors='strict').splitlines(keepends=True) if old.returncode==0 else []
        after=p.read_text().splitlines(keepends=True) if p else []
        for line in difflib.unified_diff(before,after,fromfile='a/'+name if before else '/dev/null',tofile='b/'+name if p else '/dev/null'):
            patch.append(line if line.endswith('\n') else line+'\n\\ No newline at end of file\n')
    return ''.join(patch).encode()

def package(mode):
    out,m=checked_manifest(mode)
    files={name:(out/name).read_bytes() for name in m['artifacts']}
    files['source.patch']=source_patch(source_files())
    m['source_patch_sha256']=hashlib.sha256(files['source.patch']).hexdigest()
    files['TEST_REQUEST.md']=request(m).encode()
    files['sd/3ds/firmftp/firmftp.ini']=(ROOT/'config/firmftp.ini').read_bytes()
    # Keep setup-guide links valid as well as providing the installable SD layout.
    for name in ('firmftp.ini', 'firmftp.ini.defaults', 'firmware-profiles.json'):
        files['config/'+name]=(ROOT/'config'/name).read_bytes()
    for helper in BUNDLE_TOOLS:
        files[helper]=(ROOT/'tools'/helper).read_bytes()
    files['payload-history.json']=(ROOT/'config/payload-history.json').read_bytes()
    files['firmware-profiles.json']=(ROOT/'config/firmware-profiles.json').read_bytes()
    files['dependencies.json']=(ROOT/'dependencies.json').read_bytes()
    files['host-tests.json']=(ROOT/'build/host/verified.json').read_bytes()
    from timezone_data import prepare as prepare_timezone
    cache, tz = prepare_timezone()
    m['timezone_database'] = dict(tz['pin'], storage='embedded')
    files['config/timezones.json'] = (json.dumps(tz['zones']) + '\n').encode()
    files['config/tzdb.json'] = (ROOT/'config/tzdb.json').read_bytes()
    files['licenses/LICENSE-tzdb.txt'] = (cache/'LICENSE').read_bytes()
    public_docs = documentation_files()
    for p in public_docs:
        files[str(p.relative_to(ROOT))]=p.read_bytes()
    files['result-template.txt']=(ROOT/'tests/hardware/result-template.txt').read_bytes()
    for name,p in [('LICENSE.txt',ROOT/'LICENSE.txt'),('LICENSE-libn3ds.txt',ROOT/'libraries/libn3ds/LICENSE.txt'),
                   ('LICENSE-FatFs.txt',ROOT/'libraries/libn3ds/libraries/fatfs/LICENSE.txt')]: files[name]=p.read_bytes()
    for p in sorted((ROOT/'licenses').glob('*.txt')): files['licenses/'+p.name]=p.read_bytes()
    files['README.md']=(ROOT/'README.md').read_bytes()
    # Complete corresponding source, including notices and local edits; allowlist only.
    tar=io.BytesIO()
    with tarfile.open(fileobj=tar,mode='w') as tf:
        for p in source_files()+public_docs:
            data=p.read_bytes(); info=tarfile.TarInfo('source/'+str(p.relative_to(ROOT)))
            info.size=len(data); info.mode=0o644; info.mtime=0
            tf.addfile(info,io.BytesIO(data))
        data=files['TEST_REQUEST.md']; info=tarfile.TarInfo('source/TEST_REQUEST.md')
        info.size=len(data); info.mode=0o644; info.mtime=0
        tf.addfile(info,io.BytesIO(data))
    files['source.tar']=tar.getvalue()
    m['bundle_files']={n:hashlib.sha256(b).hexdigest() for n,b in sorted(files.items())}
    files['manifest.json']=(json.dumps(m,indent=2)+'\n').encode()
    files['SHA256SUMS']=''.join(hashlib.sha256(b).hexdigest()+'  '+n+'\n' for n,b in sorted(files.items())).encode()
    write_bundle(files, m['build_id'])

def write_bundle(files, build_id):
    """Write immutable bundle members; leave the active operator request alone."""
    dest=ROOT/'dist'/build_id; dest.mkdir(parents=True,exist_ok=True)
    for name,data in files.items():
        p=dest/name; p.parent.mkdir(parents=True,exist_ok=True)
        if p.exists() and p.read_bytes()!=data: raise ValueError('Refusing to replace different bundle member '+str(p))
    for name,data in files.items():
        p=dest/name
        if not p.exists():
            with p.open('xb') as f: f.write(data)
    archive=dest.with_suffix('.zip')
    if archive.exists():
        with zipfile.ZipFile(archive) as z:
            if set(z.namelist())!=set(files) or any(z.read(n)!=b for n,b in files.items()):
                raise ValueError('Refusing to replace different ZIP: '+str(archive))
    else:
        with zipfile.ZipFile(archive,'x',zipfile.ZIP_DEFLATED) as z:
            for name,data in sorted(files.items()):
                zi=zipfile.ZipInfo(name,date_time=(2026,10,6,0,0,0)); zi.compress_type=zipfile.ZIP_DEFLATED
                z.writestr(zi,data)
    print('PACKAGED '+str(archive)+'\nSHA256 '+sha(archive))

if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--mode',choices=('debug','release'),default='debug')
    try: package(ap.parse_args().mode)
    except (OSError,ValueError,KeyError,UnicodeError) as e:
        print('PACKAGE REFUSED: '+str(e),file=sys.stderr); sys.exit(1)
