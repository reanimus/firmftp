#!/usr/bin/env python3
"""Copy a verified diagnostic bundle to an explicitly selected, backed-up SD card.
New files are synced and verified under unique temporary names before publication.
Exclusive rename is the default; --checked-rename permits a serialized fallback
for offline cards. Existing files are preserved. After verified copying, prune only superseded
firmftp payloads listed by exact filename/size/hash in this bundle's history,
including earlier milestones and rollback builds. Keep the current payload and
all unrecognized files. Host bundle archives remain available for rollback.
"""
import argparse
import ctypes
import errno
import getpass
import hashlib
import json
import os
import re
from pathlib import Path
import sys
import stat
import tempfile
from wifi_config import parse, ssid_setting

def digest(data): return hashlib.sha256(data).hexdigest()

def safe_path(root, relative):
    path=root
    for part in Path(relative).parts:
        if part in ("", ".", "..") or ":" in part: raise ValueError("Invalid SD path")
        path=path/part
        if path.is_symlink(): raise ValueError("Refusing SD symlink: "+str(path))
    return path

def same_file(path, data):
    return path.is_file() and path.stat().st_size==len(data) and path.read_bytes()==data

def rename_exclusive(source, target):
    """Publish on the same filesystem without replacing a concurrent arrival.

    POSIX os.rename() can overwrite; checking exists() first cannot prevent that
    race. Use Darwin RENAME_EXCL / Linux RENAME_NOREPLACE instead. Unsupported
    hosts/filesystems fail closed rather than falling back to replacing rename.
    Windows os.rename() already refuses an existing destination.
    """
    if os.name == 'nt':
        os.rename(source, target)
        return
    library = ctypes.CDLL(None, use_errno=True)
    if sys.platform == 'darwin':
        function = getattr(library, 'renamex_np', None)
        arguments = (os.fsencode(source), os.fsencode(target), 0x00000004)
        types = (ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint)
    elif sys.platform.startswith('linux'):
        function = getattr(library, 'renameat2', None)
        # AT_FDCWD, RENAME_NOREPLACE from Linux fcntl/stdio interfaces.
        arguments = (-100, os.fsencode(source), -100, os.fsencode(target), 1)
        types = (ctypes.c_int, ctypes.c_char_p, ctypes.c_int,
                 ctypes.c_char_p, ctypes.c_uint)
    else:
        function = None
    if function is None:
        raise OSError(errno.ENOTSUP, 'Exclusive SD rename is unavailable', str(target))
    function.argtypes = types
    function.restype = ctypes.c_int
    if function(*arguments):
        error = ctypes.get_errno()
        raise OSError(error, os.strerror(error), str(target))


def rename_checked(source, target):
    """Opt-in fallback for an offline card lacking exclusive rename support.

    The persistent empty lock file serializes cooperating deployments and is
    never removed (unlinking a locked inode would break that serialization).
    Process exit releases the advisory lock. Other tools must not write this
    directory: the OS still cannot atomically combine the check and rename.
    """
    if os.name != 'posix':
        raise OSError(errno.ENOTSUP, 'Checked rename requires POSIX locking')
    import fcntl
    lock = target.parent / '.firmftp-deploy.lock'
    descriptor = os.open(lock, os.O_RDONLY | os.O_CREAT | os.O_NOFOLLOW, 0o600)
    try:
        info = os.fstat(descriptor)
        if not stat.S_ISREG(info.st_mode) or info.st_size:
            raise ValueError('Unrecognized deployment lock file: ' + str(lock))
        fcntl.flock(descriptor, fcntl.LOCK_EX | fcntl.LOCK_NB)
        # lstat catches dangling symlinks as well as regular files/directories.
        try:
            target.lstat()
        except FileNotFoundError:
            os.rename(source, target)
        else:
            raise FileExistsError(errno.EEXIST, 'Destination appeared during deployment', str(target))
    finally:
        os.close(descriptor)


def publish_file(source, target, checked_rename):
    try:
        rename_exclusive(source, target)
    except OSError as error:
        if not checked_rename or error.errno != errno.ENOTSUP:
            raise
        rename_checked(source, target)

def sync_directory(path):
    """Sync publication metadata where supported; retain real I/O failures.

    Some removable filesystems reject directory fsync. File data is still
    synced before publication; safe media ejection remains required.
    """
    if os.name == 'nt':
        return
    descriptor = os.open(path, os.O_RDONLY | getattr(os, 'O_DIRECTORY', 0))
    try:
        try:
            os.fsync(descriptor)
        except OSError as error:
            if error.errno not in (errno.EINVAL, errno.ENOTSUP):
                raise
    finally:
        os.close(descriptor)


def install_file(target, data, *, checked_rename=False):
    """Stage/sync/read back new bytes, then publish with an exclusive rename.

    checked_rename explicitly permits a non-atomic destination check followed
    by rename when the filesystem lacks exclusive rename. No other tool may
    write the destination directory while using that fallback.
    Existing identical files are idempotent; different contents are preserved.
    Only this invocation's unique temporary inode is eligible for cleanup. A
    killed process may leave a .tmp file; later attempts ignore it and use a new
    name. Never infer ownership of previous staging files from their names.
    """
    if target.is_symlink():
        raise ValueError('Refusing SD symlink: ' + str(target))
    if target.exists():
        if not same_file(target, data):
            raise ValueError('Existing file differs: ' + str(target))
        # A prior invocation may have published before a directory-sync error.
        sync_directory(target.parent)
        return
    descriptor, name = tempfile.mkstemp(prefix='.firmftp-copy-', suffix='.tmp',
                                        dir=target.parent)
    staged = Path(name)
    identity = None
    try:
        identity = os.fstat(descriptor)
        stream = os.fdopen(descriptor, 'wb')
        descriptor = None  # The stream now owns the descriptor, including errors.
        with stream:
            if stream.write(data) != len(data):
                raise OSError('Short SD write: ' + str(target))
            stream.flush()
            os.fsync(stream.fileno())
        if not same_file(staged, data):
            raise ValueError('SD staged readback mismatch: ' + str(target))
        publish_file(staged, target, checked_rename)
        sync_directory(target.parent)
    finally:
        if descriptor is not None:
            os.close(descriptor)
        try:
            current = staged.lstat()
            if identity and (current.st_dev, current.st_ino) == (identity.st_dev, identity.st_ino):
                staged.unlink()
        except FileNotFoundError:
            pass
        except OSError:
            # Keep the original copy/verification error. This known private
            # filename may be inspected locally; do not sweep other temp files.
            print('Kept staged file after cleanup failure: ' + str(staged), file=sys.stderr)

def retired_payloads(bundle, manifest, root, current):
    name='payload-history.json'
    if name not in manifest['bundle_files']: return [] # Older bundles never authorize cleanup.
    p=bundle/name
    if p.stat().st_size>16384: raise ValueError('Payload history too large')
    data=p.read_bytes()
    if digest(data)!=manifest['bundle_files'][name]: raise ValueError('Bundle hash mismatch: '+name)
    history=json.loads(data)
    if (not isinstance(history,dict) or history.get('schema')!='firmftp-payload-history-v1' or
        not isinstance(history.get('payloads'),list) or len(history['payloads'])>128):
        raise ValueError('Invalid payload history')
    seen=set(); entries=[]
    for entry in history['payloads']:
        if not isinstance(entry,dict) or set(entry)!={'filename','bytes','sha256','role'}:
            raise ValueError('Invalid payload history entry')
        name=entry['filename']; size=entry['bytes']; sha=entry['sha256']
        if (not isinstance(name,str) or not re.fullmatch(r'firmftp-(?:m[0-6]-)?(debug|release)-[0-9a-f]{12}\.firm',name) or
            name in seen or type(size) is not int or not 0<size<=4*1024*1024 or
            not isinstance(sha,str) or not re.fullmatch(r'[0-9a-f]{64}',sha) or
            entry['role'] not in ('rollback','retired')):
            raise ValueError('Invalid payload history entry')
        seen.add(name); entries.append(entry)
    actions=[]
    for entry in entries:
        name=entry['filename']
        # Role records past test status; the operator wants old milestones removed
        # from the card too. Their host bundle archives remain available for rollback.
        if name==current: continue
        p=safe_path(root,'luma/payloads/'+name)
        if not p.exists(): continue
        if not p.is_file() or p.stat().st_size!=entry['bytes'] or digest(p.read_bytes())!=entry['sha256']:
            print('Kept unrecognized contents: '+str(p)); continue
        actions.append(entry)
    return actions

def legacy_wifi_from_scan(root, *, plaintext=False):
    """Copy a bounded, valid local selection; never echo its bytes or a parse value."""
    path=safe_path(root,'3ds/firmftp/m2.ini')
    if not path.is_file() or not 0<path.stat().st_size<=512:
        raise ValueError('--from-m2-config requires an existing M2 config of 1..512 bytes')
    values,ssid=parse(path.read_bytes(),'m2-v1')
    # Canonicalize only the NEW M3 file; leave the existing M2 bytes untouched.
    values['schema']='m3-preflight-v1'
    values.setdefault('allow_log_write','0')
    return (''.join(k+'='+values[k]+'\n' for k in
                    ('schema','export_root','firmware_profile','allow_log_write')).encode('ascii')+
            (ssid_setting(ssid) if plaintext else b'scan_ssid_hex='+ssid.hex().encode())+b'\n'+
            (b'wifi_auth=passphrase\n' if plaintext else b''))

def prepare(bundle, sd_root, enable_logs=False, ssid=None, *, reuse_config=False, keep_old=False, from_m2_config=False, checked_rename=False):
    # The caller must select a real card with its existing Luma payload directory.
    if sd_root.is_symlink(): raise ValueError("SD root must not be a symlink")
    root=sd_root.resolve(strict=True)
    if root==Path(root.anchor) or root==Path.home(): raise ValueError("Refusing broad destination")
    if not safe_path(root,"luma/payloads").is_dir():
        raise ValueError("Select the mounted SD root with existing luma/payloads/; do not select a payload folder")
    manifest=json.loads((bundle/"manifest.json").read_text())
    legacy_milestone=manifest.get("milestone","m0")
    build_id=manifest["build_id"]
    stable=manifest.get("runtime_config")=="firmftp-v1" and (manifest.get("product")=="firmftp" or legacy_milestone=="m6")
    prefix="firmftp" if stable else legacy_milestone
    if (not stable and legacy_milestone not in ("m0","m1","m2","m3","m4","m5","m6")) or not re.fullmatch(prefix+r"-(debug|release)-[a-z0-9]{1,32}",build_id):
        raise ValueError("Invalid bundle product or build ID")
    if ssid is not None and (legacy_milestone not in ('m2','m3','m4','m5') or not isinstance(ssid,bytes) or not 1<=len(ssid)<=32):
        raise ValueError('M2/M3 requires an SSID of 1..32 encoded bytes')
    if reuse_config and (enable_logs or ssid is not None):
        raise ValueError('--reuse-config cannot change log or SSID settings')
    if from_m2_config and (legacy_milestone not in ('m3','m4','m5') or reuse_config or enable_logs or ssid is not None):
        raise ValueError('--from-m2-config is for M3 only and cannot be combined with config overrides')
    payload=(build_id if stable else 'firmftp-'+build_id)+'.firm'
    retire=[] if keep_old else retired_payloads(bundle,manifest,root,payload)
    unified=manifest.get('runtime_config')=='firmftp-v1'
    if unified and (from_m2_config or enable_logs or ssid is not None):
        raise ValueError('Edit firmftp.ini locally; legacy config overrides do not apply')
    config_name="firmftp" if unified else ("m3" if legacy_milestone in ("m4","m5") else legacy_milestone)
    config="sd/3ds/firmftp/"+config_name+".ini"
    copies={config:"3ds/firmftp/"+config_name+".ini",
            ("firmftp.firm" if stable else "firmftp-"+legacy_milestone+".firm"):"luma/payloads/"+payload}
    timezone = manifest.get('timezone_database')
    if timezone is not None and (not isinstance(timezone, dict) or
            timezone.get('storage', 'sd') not in ('sd', 'embedded')):
        raise ValueError('Invalid timezone storage declaration')
    # Older verified bundles still deploy their external database. Embedded
    # builds need no SD timezone files and leave existing rollback data alone.
    if timezone is not None and timezone.get('storage', 'sd') == 'sd':
        version = manifest['timezone_database']['version']
        if not re.fullmatch(r'[0-9]{4}[a-z]', version):
            raise ValueError('Invalid timezone version')
        prefix_path = 'sd/3ds/firmftp/zoneinfo/' + version + '/'
        zones = [name for name in manifest['bundle_files'] if name.startswith(prefix_path)]
        if not zones or len(zones) > 1024:
            raise ValueError('Invalid timezone file inventory')
        for name in zones:
            parts = name[len(prefix_path):].split('/')
            if any(not re.fullmatch(r'[A-Za-z0-9_+-]+', part) for part in parts):
                raise ValueError('Invalid zoneinfo path')
            copies[name] = name[3:]
    # Archived payloads still require their original startup fixture. Current
    # payloads explicitly declare that dependency removed in the manifest.
    needs_fixture=manifest.get("startup_fixture",True)
    if type(needs_fixture) is not bool: raise ValueError("Invalid startup fixture declaration")
    if needs_fixture: copies["sd/3ds/firmftp/m0-test.bin"]="3ds/firmftp/m0-test.bin"
    # Preflight all files and destinations before creating anything.
    actions=[]
    export_value="sd:/ftp/"
    for source,dest in copies.items():
        data=(bundle/source).read_bytes()
        if digest(data)!=manifest["bundle_files"][source]: raise ValueError("Bundle hash mismatch: "+source)
        target=safe_path(root,dest)
        if source==config and from_m2_config:
            data=legacy_wifi_from_scan(root,plaintext=b'\nssid=\n' in data)
        if source==config and reuse_config:
            if not target.is_file() or not 0<target.stat().st_size<=(1536 if unified else 512):
                raise ValueError('--reuse-config requires existing bounded configuration; migrate to firmftp.ini for this build')
            data=target.read_bytes() # Preserved locally; never printed or added to bundle.
            if unified:
                from firmftp_config import parse as parse_unified
                parse_unified(data)
        if source==config and enable_logs:
            if data.count(b"\nallow_log_write=0\n")!=1: raise ValueError("Unexpected example log configuration")
            data=data.replace(b"\nallow_log_write=0\n",b"\nallow_log_write=1\n")
        if source==config and ssid is not None:
            placeholders=[p for p in (b'\nssid=\n',b'\nscan_ssid_hex=\n') if data.count(p)==1]
            if len(placeholders)!=1: raise ValueError('Unexpected scan configuration')
            placeholder=placeholders[0]
            # Preserve compatibility when provisioning an older hex-only bundle.
            setting=ssid_setting(ssid) if placeholder==b'\nssid=\n' else b'scan_ssid_hex='+ssid.hex().encode()
            data=data.replace(placeholder,b'\n'+setting+b'\n')
        if source==config and unified:
            from export_root import relative
            roots=[line.split(b'=',1)[1].rstrip(b'\r') for line in data.split(b'\n') if line.startswith(b'export_root=')]
            if len(roots)>1: raise ValueError('Duplicate export root')
            if manifest.get('fixed_sd_root') is True:
                export_value='sd:/'
            elif roots:
                export_value=roots[0].decode('ascii')
            elif manifest.get('default_export_root')=='sd:/':
                export_value='sd:/'
            else:
                raise ValueError('This older payload requires an explicit export root')
            relative(export_value)
            if export_value!='sd:/ftp/' and manifest.get('configurable_export_root') is not True and manifest.get('fixed_sd_root') is not True:
                raise ValueError('This older payload only supports sd:/ftp/')
        if target.exists() and not same_file(target,data):
            raise ValueError("Existing file differs; nothing copied: "+str(target))
        actions.append((target,data))
    from export_root import directory
    export=directory(root,export_value)
    if unified and not export.is_dir():
        raise ValueError('Configured export directory does not exist')
    for target,data in actions:
        target.parent.mkdir(parents=True,exist_ok=True)
        install_file(target, data, checked_rename=checked_rename)
        print(str(target))
    if not unified: export.mkdir(parents=True,exist_ok=True)
    # No old payload is removed unless every current file survived readback.
    for target,data in actions:
        safe_path(root,target.relative_to(root))
        if not same_file(target,data): raise ValueError('SD readback mismatch: '+str(target))
    removed=[]
    for entry in retire:
        target=safe_path(root,'luma/payloads/'+entry['filename'])
        if (not target.is_file() or target.stat().st_size!=entry['bytes'] or
            digest(target.read_bytes())!=entry['sha256']):
            raise ValueError('Old payload changed; cleanup stopped: '+str(target))
        target.unlink() # Exact recognized file only; never recursive.
        removed.append(str(target)); print('Removed superseded payload: '+str(target))
    return removed

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bundle",type=Path,default=Path(__file__).resolve().parent,
                    help="Unpacked bundle directory (defaults to this script's directory)")
    ap.add_argument("--sd-root",required=True,type=Path,help="Mounted SD root, e.g. /Volumes/3DS_SPARE")
    ap.add_argument("--enable-logs",action="store_true",help="Opt in to one new diagnostic log per boot, still requiring a local A press")
    ap.add_argument("--prompt-ssid",action="store_true",help="Prompt privately for the known AP SSID and put it only in the SD M2/M3 config; no Wi-Fi password")
    ap.add_argument('--reuse-config',action='store_true',help='Preserve existing SD configuration without prompting; payload validates it at launch')
    ap.add_argument('--from-m2-config',action='store_true',help='Create M3 config from the existing private M2 selection/log setting, preserving the M2 file')
    ap.add_argument('--keep-old',action='store_true',help='Keep all older firmftp payloads, including earlier milestones and rollback builds')
    ap.add_argument('--checked-rename', action='store_true', help='Allow locked check-then-rename if exclusive rename is unsupported; no other tool may write the mounted SD during deployment')
    args=ap.parse_args()
    try:
        ssid=None
        if args.prompt_ssid:
            if not sys.stdin.isatty(): raise ValueError('--prompt-ssid requires a local terminal')
            ssid=getpass.getpass('Known AP SSID (hidden; saved only on the SD): ').encode('utf-8')
        prepare(args.bundle,args.sd_root,args.enable_logs,ssid,reuse_config=args.reuse_config,
                keep_old=args.keep_old,from_m2_config=args.from_m2_config,checked_rename=args.checked_rename)
    except (OSError,ValueError,KeyError) as e: ap.exit(1,str(e)+"\n")

if __name__=="__main__": main()
