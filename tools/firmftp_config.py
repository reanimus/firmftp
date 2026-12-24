#!/usr/bin/env python3
"""Validate or migrate private settings into one firmftp.ini on an explicit SD.
Never print credentials. Migration creates a new file and preserves all legacy
files for rollback; an existing unified file is validated, never overwritten.
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import sys
from prepare_sd import safe_path
from wifi_config import parse as wifi_parse,ssid_setting
from setup_ftp import parse as ftp_parse

DEFAULTS='''# Trusted-LAN defaults. Credentials can be changed in Settings.
schema=firmftp-v1
# FTP always shares the whole SD card.
firmware_profile=ar6014-nwm-11264
nand_keys_path=sd:/gm9/out/aeskeydb.bin
brightness=0.4
screen_timeout_seconds=300
new3ds_boost=1
low_battery_lock=1
critical_battery_drain=1
log_level=info
# Optional per-output overrides (otherwise inherit log_level):
#log_display_level=info
#log_file_level=debug
log_file=0
log_scrollback_bytes=196608
log_file_max_bytes=1048576
log_keep_files=8
log_theme=system
timezone=
timezone_offset_minutes=0
ip_mode=dhcp
# IPv4 fields below apply only to an explicit SSID.
# For manual IPv4, use ip_mode=static and set address and netmask:
#ip_address=192.168.1.50
#ip_netmask=255.255.255.0
# Gateway is optional; omitted or 0.0.0.0 means local subnet only.
#ip_gateway=192.168.1.1
# Empty/omitted SSID uses saved NAND networks and their paired IP settings.
# Explicit SSID bypasses saved networks; its security/key settings apply together.
ssid=
# wpa2-aes (default), wpa-tkip, wpa-aes, wpa2-tkip, or wep.
wifi_security=wpa2-aes
# For WEP replace wifi_passphrase with wifi_wep_key_hex (10/26/32 hex digits).
# WEP-only: wifi_wep_key_index=0..3; wifi_wep_auth=open or shared.
wifi_passphrase=
mode=ftp
# Connect to firmftp.local; empty disables mDNS and FTP discovery.
mdns_hostname=firmftp
username=root
password=alpine
port=21
passive_first=50010
passive_last=50073
max_sessions=4
write_protect=1
upload_mode=staged
'''
MAX_BYTES=1536
# Names accepted by source/settings.c for the on-screen log colors.
LOG_THEMES=(b'system',b'solarized-light',b'solarized-dark',b'gruvbox-dark',b'dracula',b'nord',b'catppuccin-mocha',b'tokyo-night',b'atom-one-dark',b'rose-pine')

def parse(data):
    if not isinstance(data,bytes) or not 0<len(data)<=MAX_BYTES:raise ValueError('Invalid unified configuration size')
    values={}
    for line in data.split(b'\n'):
        if line.endswith(b'\r'):line=line[:-1]
        if len(line)>127 or any(b<32 or b==127 for b in line):raise ValueError('Invalid unified configuration line')
        if not line or line.startswith(b'#'):continue
        k,sep,v=line.partition(b'=')
        if not sep or k in values:raise ValueError('Invalid or duplicate unified setting')
        values[k]=v
    allowed={b'log_theme',b'new3ds_boost',b'low_battery_lock',b'critical_battery_drain',b'screen_timeout_seconds',b'timezone',b'brightness',b'backlight',b'mdns_hostname',b'wifi_security',b'wifi_wep_key_hex',b'wifi_wep_key_index',b'wifi_wep_auth',b'ip_mode',b'ip_address',b'ip_netmask',b'ip_gateway',b'nand_keys_path',b'schema',b'export_root',b'firmware_profile',b'allow_log_write',b'ssid',b'scan_ssid_hex',b'wifi_passphrase',b'wifi_pmk',b'mode',b'username',b'password',b'port',b'passive_first',b'passive_last',b'max_sessions',b'allow_writes',b'write_protect',b'log_level',b'log_display_level',b'log_file_level',b'log_file',b'log_scrollback_bytes',b'log_file_max_bytes',b'log_keep_files',b'timezone_offset_minutes',b'upload_mode'}
    if values.get(b'schema')!=b'firmftp-v1' or set(values)-allowed:raise ValueError('Unsupported unified configuration')
    # Current payloads always export SD, including when reading an older INI.
    values[b'export_root']=b'sd:/'  # Obsolete input is ignored; fixed whole-SD export.
    hostname=values.get(b'mdns_hostname',b'firmftp')
    if hostname and not re.fullmatch(rb'[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?',hostname):raise ValueError('Invalid mDNS hostname')
    if values.get(b'new3ds_boost', b'1') not in (b'0', b'1'):
        raise ValueError('Invalid New 3DS boost setting')
    for key in (b'low_battery_lock', b'critical_battery_drain'):
        if values.get(key, b'1') not in (b'0', b'1'):
            raise ValueError('Invalid battery protection setting')
    if values.get(b'log_theme', b'system') not in LOG_THEMES:
        raise ValueError('Invalid log theme')
    timeout = values.get(b'screen_timeout_seconds', b'300')
    if not re.fullmatch(rb'[0-9]{1,3}', timeout) or int(timeout) not in (0, 30, 60, 120, 300, 600):
        raise ValueError('Invalid screen timeout')
    brightness=values.get(b'brightness',b'0.4')
    if not re.fullmatch(rb'[01](?:\.[0-9]{1,6})?',brightness) or float(brightness)>1:raise ValueError('Invalid brightness fraction')
    backlight=values.get(b'backlight',b'64')
    if not re.fullmatch(rb'[0-9]{1,3}',backlight) or not 16<=int(backlight)<=142:raise ValueError('Invalid backlight luminance')
    for key in (b'log_level',b'log_display_level',b'log_file_level'):
        if values.get(key,b'info') not in (b'error',b'warn',b'info',b'debug'):raise ValueError('Invalid log level')
    if b'log_file' in values and b'allow_log_write' in values:raise ValueError('Duplicate file logging setting')
    if values.get(b'log_file',values.get(b'allow_log_write',b'0')) not in (b'0',b'1'):raise ValueError('Invalid log file setting')
    scroll=values.get(b'log_scrollback_bytes',b'196608')
    if not re.fullmatch(b'[0-9]+',scroll) or not 1650<=int(scroll)<=8388608:raise ValueError('Invalid scrollback byte limit')
    for key,default,low,high in ((b'log_file_max_bytes',b'1048576',4096,16777216),(b'log_keep_files',b'8',1,32)):
        value=values.get(key,default)
        if not re.fullmatch(b'[0-9]+',value) or not low<=int(value)<=high:raise ValueError('Invalid log rotation limit')
    zone = values.get(b'timezone', b'')
    if zone:
        from timezone_data import names as timezone_names
        if zone.decode('ascii') not in timezone_names():
            raise ValueError('Unknown IANA timezone')
    for key,limit in ((b'timezone_offset_minutes',840),):
        value=values.get(key,b'0')
        if not re.fullmatch(b'-?[0-9]+',value) or not -limit<=int(value)<=limit:raise ValueError('Invalid clock offset')
    path=values.get(b'nand_keys_path',b'sd:/gm9/out/aeskeydb.bin')
    if (not 5<=len(path)<112 or not path.startswith(b'sd:/')
        or any(c<32 or c>126 or c in b':\\*?"<>|' for c in path[4:])
        or any(not part or part in (b'.',b'..') or part.endswith((b'.',b' ')) for part in path[4:].split(b'/'))):
        raise ValueError('Invalid NAND key database path')
    wk={b'firmware_profile',b'allow_log_write',b'ssid',b'scan_ssid_hex'}
    fk={b'export_root',b'mode',b'username',b'password',b'port',b'passive_first',b'passive_last',b'max_sessions',b'allow_writes',b'write_protect',b'upload_mode'}
    wifi=b'schema=m3-preflight-v1\nwifi_auth=passphrase\nexport_root=sd:/ftp/\n'+b''.join(k+b'='+v+b'\n' for k,v in values.items() if k in wk)
    ftp=b'schema=m4-v1\n'+b''.join(k+b'='+v+b'\n' for k,v in values.items() if k in fk)
    if b'firmware_profile' not in values:wifi+=b'firmware_profile=ar6014-nwm-11264\n'
    _,ssid=wifi_parse(wifi,'m3-preflight-v1',require_ssid=False)
    ftp_parse(ftp,configurable_root=True)
    if len(set(values)&{b'wifi_passphrase',b'wifi_pmk',b'wifi_wep_key_hex'})>1:raise ValueError('Duplicate Wi-Fi credential')
    if ssid:
        keys=set(values)&{b'wifi_passphrase',b'wifi_pmk',b'wifi_wep_key_hex'}
        if len(keys)!=1:raise ValueError('Specify exactly one Wi-Fi credential')
        security=values.get(b'wifi_security',b'wpa2-aes')
        if security not in (b'wpa2-aes',b'wpa-tkip',b'wpa-aes',b'wpa2-tkip',b'wep'):
            raise ValueError('Invalid Wi-Fi security mode')
        if security==b'wep':
            key=values.get(b'wifi_wep_key_hex',b'')
            if len(key) not in (10,26,32) or not re.fullmatch(b'[0-9a-fA-F]+',key):
                raise ValueError('Invalid WEP key')
            if values.get(b'wifi_wep_key_index',b'0') not in (b'0',b'1',b'2',b'3'):
                raise ValueError('Invalid WEP key index')
            if values.get(b'wifi_wep_auth',b'open') not in (b'open',b'shared'):
                raise ValueError('Invalid WEP authentication')
        elif any(k in values for k in (b'wifi_wep_key_hex',b'wifi_wep_key_index',b'wifi_wep_auth')):
            raise ValueError('WEP settings require WEP security')
        elif b'wifi_passphrase' in keys:
            v=values[b'wifi_passphrase']
            if not 8<=len(v)<=63 or any(b<32 or b>126 for b in v):raise ValueError('Invalid Wi-Fi passphrase')
        elif not re.fullmatch(b'[0-9a-fA-F]{64}',values[b'wifi_pmk']):raise ValueError('Invalid Wi-Fi PMK')
        mode=values.get(b'ip_mode',b'dhcp')
        fields={b'ip_address',b'ip_netmask',b'ip_gateway'}
        present=set(values)&fields
        if (mode not in (b'dhcp',b'static') or
            (not {b'ip_address',b'ip_netmask'}<=present if mode==b'static' else bool(present))):
            raise ValueError('Static IP requires address and netmask; DHCP takes no static settings')
        if mode==b'static':
            def address(key):
                text=values.get(key,b'0.0.0.0')
                if not re.fullmatch(rb'(?:0|[1-9][0-9]{0,2})(?:\.(?:0|[1-9][0-9]{0,2})){3}',text):
                    raise ValueError('Invalid dotted-decimal IPv4 address')
                octets=[int(part) for part in text.split(b'.')]
                if any(part>255 for part in octets):raise ValueError('Invalid IPv4 octet')
                return int.from_bytes(bytes(octets),'big')
            ip,mask,gateway=(address(key) for key in (b'ip_address',b'ip_netmask',b'ip_gateway'))
            host_mask=mask^0xffffffff
            def usable_host(value):
                return 0<value>>24<224 and value>>24!=127 and value&host_mask not in (0,host_mask)
            if (not mask or host_mask<3 or host_mask&(host_mask+1) or not usable_host(ip)
                or (gateway and (not usable_host(gateway) or gateway==ip or gateway&mask!=ip&mask))):
                raise ValueError('Invalid static IPv4 subnet or gateway')
    else:
        # Return effective settings: orphan credentials/IP never reach callers.
        for key in (b'wifi_security',b'wifi_wep_key_hex',b'wifi_wep_key_index',b'wifi_wep_auth',b'ip_mode',b'ip_address',b'ip_netmask',b'ip_gateway',b'wifi_passphrase',b'wifi_pmk'):
            values.pop(key,None)
    return values

def bounded_read(path,maximum):
    if not path.is_file() or not 0<path.stat().st_size<=maximum:raise ValueError('Invalid configuration input size')
    data=path.read_bytes()
    if not 0<len(data)<=maximum:raise ValueError('Configuration changed size')
    return data

def legacy_key(root,wifi,ssid):
    if wifi.get('wifi_auth','auth_file')=='auth_file':
        pool=bounded_read(safe_path(root,'3ds/firmftp/m3-auth.bin'),1148)
        if (len(pool)!=1148 or pool[:9]!=b'FFM3AUTH\1' or pool[9]!=len(ssid) or pool[10]!=32 or pool[11] not in (1,2)
            or not any(pool[12:28]) or pool[28:60]!=ssid.ljust(32,b'\0') or hashlib.sha256(pool[:-32]).digest()!=pool[-32:]):
            raise ValueError('Invalid legacy credential file')
        nonces=[pool[92+i*32:124+i*32] for i in range(32)]
        if len(set(nonces))!=32 or any(not any(n) for n in nonces) or bool(any(pool[60:92]))!=(pool[11]==1):raise ValueError('Invalid legacy credential file')
        if pool[11]==1:return b'wifi_pmk='+pool[60:92].hex().encode()
    psk=bounded_read(safe_path(root,'3ds/firmftp/m3-psk.txt'),65)
    if len(psk)>65:raise ValueError('Invalid legacy passphrase')
    if psk.endswith(b'\n'):
        psk=psk[:-1]
        if psk.endswith(b'\r'):psk=psk[:-1]
    if not 8<=len(psk)<=63 or any(b<32 or b>126 for b in psk):raise ValueError('Invalid legacy passphrase')
    return b'wifi_passphrase='+psk

def migrate(root):
    if root.is_symlink():raise ValueError('Symlink destination')
    root=root.resolve(strict=True)
    if root==Path(root.anchor) or root==Path.home() or not safe_path(root,'luma/payloads').is_dir():raise ValueError('Select SD root')
    dest=safe_path(root,'3ds/firmftp/firmftp.ini')
    if dest.exists():parse(bounded_read(dest,MAX_BYTES));return False
    if not safe_path(root,'ftp').is_dir():raise ValueError('Select legacy SD root with its ftp directory')
    wp=safe_path(root,'3ds/firmftp/m3.ini');fp=safe_path(root,'3ds/firmftp/m4.ini')
    wb=bounded_read(wp,512);fb=bounded_read(fp,512);wifi,ssid=wifi_parse(wb,'m3-preflight-v1');ftp=ftp_parse(fb)
    lines=[b'schema=firmftp-v1',b'firmware_profile=ar6014-nwm-11264',b'allow_log_write='+wifi.get('allow_log_write','0').encode(),ssid_setting(ssid),legacy_key(root,wifi,ssid)]
    lines += [(k+'='+ftp[k]).encode('ascii') for k in ('mode','username','password','port','passive_first','passive_last','max_sessions','allow_writes')]
    data=b'\n'.join(lines)+b'\n';parse(data)
    identity=None;ok=False
    try:
        fd=os.open(dest,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600);st=os.fstat(fd);identity=(st.st_dev,st.st_ino)
        with os.fdopen(fd,'wb') as f:
            if f.write(data)!=len(data):raise OSError('Short configuration write')
            f.flush();os.fsync(f.fileno())
        if dest.read_bytes()!=data or wp.read_bytes()!=wb or fp.read_bytes()!=fb:raise OSError('Configuration verification failed')
        ok=True
    finally:
        if identity and not ok and dest.exists() and not dest.is_symlink():
            st=dest.stat()
            if (st.st_dev,st.st_ino)==identity:dest.unlink()
    return True

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--sd-root',type=Path,required=True);a=p.parse_args()
    try:
        changed=migrate(a.sd_root)
        print('Unified firmftp.ini '+('created and verified' if changed else 'already exists and is valid')+'. Legacy files preserved; no secrets printed.')
    except (OSError,ValueError,UnicodeError):p.exit(1,'Configuration migration failed; check existing settings and explicit SD destination. No secrets printed.\n')
if __name__=='__main__':main()
