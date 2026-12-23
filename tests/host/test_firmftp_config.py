import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import firmftp_config as cfg
from build import ROOT
from setup_auth import make_material
from prepare_sd import prepare

class UnifiedConfig(unittest.TestCase):
    def setUp(self):
        self.root=Path(tempfile.mkdtemp(prefix='unified-',dir=ROOT/'build/host'))
        (self.root/'luma/payloads').mkdir(parents=True);(self.root/'ftp').mkdir();self.private=self.root/'3ds/firmftp';self.private.mkdir(parents=True)
        self.wifi=b'schema=m3-preflight-v1\nexport_root=sd:/ftp/\nfirmware_profile=ar6014-nwm-11264\nallow_log_write=1\nwifi_auth=passphrase\nssid=Cafe #=\n'
        self.ftp=b'schema=m4-v1\nexport_root=sd:/ftp/\nmode=ftp\nusername=user\npassword= test #= password \nport=2121\npassive_first=50010\npassive_last=50073\nmax_sessions=4\nallow_writes=1\n'
        (self.private/'m3.ini').write_bytes(self.wifi);(self.private/'m4.ini').write_bytes(self.ftp);(self.private/'m3-psk.txt').write_bytes(b' passphrase #= \r\n')
    def target(self,data):
        return subprocess.check_output([str(ROOT/'build/host/test-firmftp-config'),'--parse'],input=data)==b'\0'
    def test_port_bounds_and_default(self):
        base = cfg.DEFAULTS.encode()
        self.assertEqual(cfg.parse(base)[b'port'], b'21')
        # Compare host validation with the actual native parser at each bound.
        for port, first, last, valid in (
                (1, 2, 5, True), (21, 1, 4, True), (1023, 50010, 50073, True),
                (1024, 50010, 50073, True), (2121, 50010, 50073, True),
                (65535, 65531, 65534, True), (21, 65532, 65535, True),
                (0, 50010, 50073, False), (65536, 50010, 50073, False),
                (21, 0, 4, False), (21, 1, 0, False), (21, 65532, 65536, False),
                (21, 1, 3, False), (21, 1, 21, False), (21, 8, 4, False),
                (21, 22, 278, False)):
            data = base.replace(b'port=21\n', ('port=%d\n' % port).encode())
            data = data.replace(b'passive_first=50010', ('passive_first=%d' % first).encode())
            data = data.replace(b'passive_last=50073', ('passive_last=%d' % last).encode())
            with self.subTest(port=port, first=first, last=last):
                self.assertEqual(self.target(data), valid)
                if valid:
                    self.assertEqual(int(cfg.parse(data)[b'port']), port)
                else:
                    with self.assertRaises(ValueError):
                        cfg.parse(data)

    def test_new3ds_boost(self):
        base = cfg.DEFAULTS.encode().replace(b'new3ds_boost=1\n', b'')
        self.assertTrue(self.target(base))
        for value in (b'0', b'1'):
            data = base + b'new3ds_boost=' + value + b'\n'
            self.assertTrue(self.target(data))
            self.assertEqual(cfg.parse(data)[b'new3ds_boost'], value)
        for value in (b'', b'01', b'2', b'true', b'0\nnew3ds_boost=1'):
            data = base + b'new3ds_boost=' + value + b'\n'
            self.assertFalse(self.target(data))
            with self.assertRaises(ValueError):
                cfg.parse(data)

    def test_battery_protection(self):
        for name in (b'low_battery_lock', b'critical_battery_drain'):
            base = cfg.DEFAULTS.encode().replace(name + b'=1\n', b'')
            self.assertTrue(self.target(base))
            for value in (b'0', b'1'):
                data = base + name + b'=' + value + b'\n'
                self.assertTrue(self.target(data))
                self.assertEqual(cfg.parse(data)[name], value)
            for value in (b'', b'01', b'2', b'true', b'0\n' + name + b'=1'):
                data = base + name + b'=' + value + b'\n'
                self.assertFalse(self.target(data))
                with self.assertRaises(ValueError):
                    cfg.parse(data)

    def test_screen_timeout(self):
        template = cfg.DEFAULTS.encode()
        key = b'screen_timeout_seconds='
        base = template.replace(key + b'300\n', b'')
        self.assertTrue(self.target(base))
        for value in (b'0', b'30', b'60', b'120', b'300', b'600'):
            data = base + key + value + b'\n'
            self.assertTrue(self.target(data))
            self.assertEqual(cfg.parse(data)[key[:-1]], value)
        for value in (b'', b'-1', b'15', b'31', b'0010', b'601', b'0.0', b'0\n' + key + b'30'):
            data = base + key + value + b'\n'
            self.assertFalse(self.target(data))
            with self.assertRaises(ValueError):
                cfg.parse(data)

    def test_backlight(self):
        base=cfg.DEFAULTS.encode().replace(b'username=\n',b'username=user\n').replace(b'password=\n',b'password=test\n').replace(b'backlight=64\n',b'')
        self.assertTrue(self.target(base))
        for value,valid in ((b'16',True),(b'20',True),(b'64',True),(b'117',True),
                            (b'142',True),(b'064',True),(b'15',False),(b'143',False),
                            (b'',False),(b'-1',False),(b'1.5',False),(b'0064',False)):
            data=base+b'backlight='+value+b'\n'
            self.assertEqual(self.target(data),valid,value)
            if valid:
                self.assertEqual(cfg.parse(data)[b'backlight'],value)
            else:
                with self.assertRaises(ValueError):cfg.parse(data)
        duplicate=base+b'backlight=64\nbacklight=32\n'
        self.assertFalse(self.target(duplicate))
        with self.assertRaises(ValueError):cfg.parse(duplicate)

    def test_normalized_brightness(self):
        base=cfg.DEFAULTS.encode().replace(b'username=\n',b'username=user\n').replace(b'password=\n',b'password=test\n').replace(b'brightness=0.4\n',b'')
        for value,valid in ((b'0',True),(b'1',True),(b'0.0',True),(b'1.000000',True),
                            (b'0.123456',True),(b'1.000001',False),(b'NaN',False),
                            (b'inf',False),(b'-0.1',False),(b'.5',False),(b'0.',False),
                            (b'1e0',False),(b'0.1234567',False),(b'64',False)):
            data=base+b'brightness='+value+b'\n'
            self.assertEqual(self.target(data),valid,value)
            if valid:cfg.parse(data)
            else:
                with self.assertRaises(ValueError):cfg.parse(data)
        data=base+b'brightness=0.2\nbrightness=0.4\n'
        self.assertFalse(self.target(data))
        with self.assertRaises(ValueError):cfg.parse(data)

    def test_aggregate_field_bounds(self):
        # Exercise the actual native parser alongside host validation. Saved
        # NAND profiles are the default; INI IP/key values must not leak into it.
        fields = {
            b'schema': b'firmftp-v1', b'export_root': b'sd:/' + b'a' * 106 + b'/',
            b'firmware_profile': b'ar6014-nwm-11264', b'mode': b'memory',
            b'username': b'u' * 32, b'password': b'p' * 64,
            b'port': b'65535', b'passive_first': b'50000', b'passive_last': b'50255',
            b'max_sessions': b'00032', b'allow_writes': b'1', b'upload_mode': b'staged',
            b'mdns_hostname': b'h' * 63, b'nand_keys_path': b'sd:/' + b'k' * 107,
            b'log_level': b'debug', b'log_display_level': b'error',
            b'log_file_level': b'debug', b'log_file': b'1',
            b'log_scrollback_bytes': b'8388608', b'log_file_max_bytes': b'16777216',
            b'log_keep_files': b'32', b'timezone_offset_minutes': b'-840',
        }
        network = {b'ip_mode': b'static', b'ip_address': b'192.168.100.254',
                   b'ip_netmask': b'255.255.255.0', b'ip_gateway': b'192.168.100.253',
                   b'wifi_security': b'wpa2-aes', b'wifi_passphrase': b'p' * 63}
        for ssid in ({}, {b'ssid': b's' * 32}, {b'scan_ssid_hex': b'ff' * 32}):
            values = fields.copy()
            values.update(network)
            values.update(ssid)
            data = b''.join(k + b'=' + v + b'\n' for k, v in values.items())
            for reverse in (False, True):
                ordered = b'\n'.join(reversed(data.splitlines())) + b'\n' if reverse else data
                self.assertTrue(self.target(ordered))
                effective = cfg.parse(ordered)
                if not ssid:
                    self.assertNotIn(b'ip_address', effective)
                    self.assertNotIn(b'wifi_passphrase', effective)
                # Pad only comments/blank lines, preserving the 127-byte line cap.
                padded = ordered
                while len(padded) < cfg.MAX_BYTES:
                    take = min(128, cfg.MAX_BYTES - len(padded))
                    padded += b'#' + b'x' * (take - 2) + b'\n' if take > 1 else b'\n'
                self.assertEqual(len(padded), cfg.MAX_BYTES)
                self.assertTrue(self.target(padded))
                cfg.parse(padded)
                self.assertFalse(self.target(padded + b'\n'))
                with self.assertRaises(ValueError):
                    cfg.parse(padded + b'\n')
        # Rejected forwarding overflow and duplicate aliases still zero native
        # output, even after a complete valid config has been read.
        for suffix in (b'ssid=x\n' * 60, b'password=x\n' * 35):
            invalid = data + suffix
            self.assertLessEqual(len(invalid), cfg.MAX_BYTES)
            self.assertFalse(self.target(invalid))
            with self.assertRaises(ValueError):
                cfg.parse(invalid)

    def test_legacy_security_parity(self):
        cfg.migrate(self.root)
        base=b'\n'.join(line for line in (self.private/'firmftp.ini').read_bytes().split(b'\n')
                        if not line.startswith(b'wifi_passphrase='))+b'\n'
        modes=(b'wpa2-aes',b'wpa-tkip',b'wpa-aes',b'wpa2-tkip',b'wep',b'open',b'auto',b'WPA',b'')
        credentials=(b'wifi_passphrase=testing password',b'wifi_pmk='+b'01'*32,
                     b'wifi_wep_key_hex='+b'01'*5,b'wifi_wep_key_hex='+b'00'*13,
                     b'wifi_wep_key_hex='+b'10'*16,b'wifi_wep_key_hex='+b'01'*6,
                     b'wifi_wep_key_hex=001122GGAA')
        for mode in modes:
            for credential in credentials:
                for options in (b'',b'wifi_wep_auth=open\n',b'wifi_wep_auth=shared\nwifi_wep_key_index=3\n',
                                b'wifi_wep_auth=auto\n',b'wifi_wep_key_index=4\n'):
                    wep=credential.startswith(b'wifi_wep_key_hex=')
                    valid=(mode==b'wep' and wep and len(credential.split(b'=')[1]) in (10,26,32)
                           and b'GG' not in credential and b'auto' not in options and b'=4' not in options)
                    valid |= mode in modes[:4] and not wep and not options
                    data=base+b'wifi_security='+mode+b'\n'+credential+b'\n'+options
                    with self.subTest(mode=mode,credential=credential,options=options):
                        self.assertEqual(self.target(data),bool(valid))
                        if valid:cfg.parse(data)
                        else:
                            with self.assertRaises(ValueError):cfg.parse(data)
        orphan=base.replace(b'ssid=Cafe #=\n',b'ssid=\n')+b'wifi_security=invalid\nwifi_wep_key_hex=garbage\nwifi_wep_auth=bad\n'
        self.assertTrue(self.target(orphan));self.assertNotIn(b'wifi_security',cfg.parse(orphan))

    def test_mdns_hostname_parity(self):
        cfg.migrate(self.root);base=(self.private/'firmftp.ini').read_bytes()
        base=b'\n'.join(line for line in base.split(b'\n') if not line.startswith(b'mdns_hostname='))+b'\n'
        good=[b'',b'firmftp',b'My-3DS',b'1',b'a'*63]
        bad=[b'a'*64,b'-3ds',b'3ds-',b'3ds.local',b'a..b',b'a_b',b'a b',b' ',b'caf\xc3\xa9',b'name#',b'name=']
        for hostname in good+bad:
            data=base+b'mdns_hostname='+hostname+b'\n'
            with self.subTest(hostname=hostname):
                self.assertEqual(self.target(data),hostname in good)
                if hostname in good:cfg.parse(data)
                else:
                    with self.assertRaises(ValueError):cfg.parse(data)
        duplicate=base+b'mdns_hostname=one\nmdns_hostname=two\n'
        self.assertFalse(self.target(duplicate))
        with self.assertRaises(ValueError):cfg.parse(duplicate)
        # This is service configuration, independent of a saved/explicit SSID.
        saved=base.replace(b'ssid=Cafe #=\n',b'ssid=\n')+b'mdns_hostname=saved-3ds\n'
        self.assertTrue(self.target(saved));cfg.parse(saved)

    def test_fixed_sd_root(self):
        cfg.migrate(self.root)
        base=(self.private/'firmftp.ini').read_bytes()
        self.assertNotIn(b'export_root=', base)
        for value in (None,b'',b'sd:/',b'sd:/Missing/',b'sd:/Shared/',b'nand:/',b'sd:/../'):
            data=base if value is None else base+b'export_root='+value+b'\n'
            with self.subTest(value=value):
                self.assertTrue(self.target(data))
                self.assertEqual(cfg.parse(data)[b'export_root'],b'sd:/')
        data=base+b'export_root=sd:/\nexport_root=sd:/ftp/\n'
        self.assertFalse(self.target(data))
        with self.assertRaises(ValueError):cfg.parse(data)

    def test_write_protection(self):
        cfg.migrate(self.root);base=(self.private/'firmftp.ini').read_bytes()
        for value in (b'0',b'1',b'',b'2',b'-1'):
            data=base+b'write_protect='+value+b'\n'
            self.assertEqual(self.target(data),value in (b'0',b'1'))
            if value in (b'0',b'1'):cfg.parse(data)
            else:
                with self.assertRaises(ValueError):cfg.parse(data)

    def test_system_network_fallback_parity(self):
        cfg.migrate(self.root);base=(self.private/'firmftp.ini').read_bytes()
        base=b'\n'.join(line for line in base.split(b'\n') if not line.startswith((b'ssid=',b'wifi_passphrase=',b'firmware_profile=')))
        for ssid in (b'',b'ssid=\n',b'scan_ssid_hex=\n'):
            for orphan in (b'',b'wifi_passphrase=\n',b'wifi_pmk=invalid\n',
                           b'ip_mode=static\nip_address=invalid\n',
                           b'ip_mode=invalid\nip_gateway=999\n'):
                data=base+ssid+orphan
                self.assertTrue(self.target(data))
                effective=cfg.parse(data)
                self.assertFalse(set(effective)&{b'wifi_passphrase',b'wifi_pmk',b'ip_mode',b'ip_address',b'ip_gateway'})
                self.assertFalse(self.target(data+b'ssid=Explicit\n'))
        for duplicate in (b'ssid=\nscan_ssid_hex=\n',b'wifi_pmk=\nwifi_passphrase=\n',b'ip_mode=static\nip_mode=dhcp\n'):
            self.assertFalse(self.target(base+duplicate))
            with self.assertRaises(ValueError):cfg.parse(base+duplicate)

    def test_static_ipv4_parity(self):
        cfg.migrate(self.root);base=(self.private/'firmftp.ini').read_bytes()
        defaults={b'ip_mode':b'static',b'ip_address':b'192.0.2.42',
                  b'ip_netmask':b'255.255.255.0',b'ip_gateway':b'192.0.2.1'}
        cases=[({},True),(defaults,True)]
        for missing in defaults:
            cases.append(({k:v for k,v in defaults.items() if k!=missing},missing==b'ip_gateway'))
        cases += [({b'ip_mode':v},v==b'dhcp') for v in (b'dhcp',b'static',b'',b'auto',b'DHCP')]
        for key,good,bad in (
            (b'ip_address',[b'192.0.2.2',b'192.0.2.254'],
             [b'0.0.0.0',b'127.0.0.1',b'224.0.0.1',b'255.255.255.255',b'192.0.2.0',b'192.0.2.255']),
            (b'ip_netmask',[b'255.255.255.0',b'255.255.0.0',b'128.0.0.0'],
             [b'0.0.0.0',b'255.0.255.0',b'255.255.255.255',b'255.255.255.254',b'127.0.0.0']),
            (b'ip_gateway',[b'0.0.0.0',b'192.0.2.254'],
             [b'192.0.2.42',b'192.0.3.1',b'192.0.2.0',b'192.0.2.255',b'127.0.0.1',b'224.0.0.1'])):
            for value in good+bad:
                cases.append((defaults|{key:value},value in good))
            for value in (b'',b'192.0.2',b'192.0.2.1.1',b'192.0.2.256',b'192.0.02.1',
                          b'0xc0.0.2.1',b'3221225985',b'192.0.2.-1',b'192.0.2.+1',
                          b' 192.0.2.1',b'192.0.2.1 ',b'192..2.1',b'999999999999999.0.2.1'):
                cases.append((defaults|{key:value},False))
        cases += [(defaults|{b'ip_mode':b'dhcp'},False),
                  (defaults|{b'ip_address':b'192.0.2.2',b'ip_netmask':b'255.255.255.252'},True)]
        for settings,valid in cases:
            for ordered in (list(settings.items()),list(reversed(settings.items()))):
                data=base+b''.join(k+b'='+v+b'\n' for k,v in ordered)
                with self.subTest(settings=settings):
                    self.assertEqual(self.target(data),valid)
                    if valid:cfg.parse(data)
                    else:
                        with self.assertRaises(ValueError):cfg.parse(data)
        for key,value in defaults.items():
            data=base+b''.join(k+b'='+v+b'\n' for k,v in defaults.items())+key+b'='+value+b'\n'
            self.assertFalse(self.target(data))
            with self.assertRaises(ValueError):cfg.parse(data)

    def test_nand_key_path_parity(self):
        cfg.migrate(self.root);base=(self.private/'firmftp.ini').read_bytes()
        good=['sd:/gm9/out/aeskeydb.bin','sd:/Private keys/custom.bin','sd:/'+('a'*107)]
        bad=['','sd:/','1:/key.bin','sdmc:/key.bin','sd:/../key.bin','sd://key.bin',
             'sd:/folder./key.bin','sd:/folder /key.bin','sd:/a:b','sd:/a\\b','sd:/key*',
             'sd:/'+('a'*108),'sd:/key.bin/','sd:/café.bin']
        for path in good+bad:
            data=base+b'nand_keys_path='+path.encode()+b'\n'
            with self.subTest(path=path):
                self.assertEqual(self.target(data),path in good)
                if path in good:cfg.parse(data)
                else:
                    with self.assertRaises(ValueError):cfg.parse(data)
        duplicate=base+b'nand_keys_path=sd:/key.bin\n'*2
        self.assertFalse(self.target(duplicate))
        with self.assertRaises(ValueError):cfg.parse(duplicate)

    def test_log_rotation_limits(self):
        cfg.migrate(self.root);base=(self.private/'firmftp.ini').read_bytes()
        for key,low,high in [('log_file_max_bytes',4096,16777216),('log_keep_files',1,32)]:
            for value in ['0',str(low-1),str(low),str(high),str(high+1),'999999999999999999999999','-1','1.5','']:
                data=base+key.encode()+b'='+value.encode()+b'\n'
                valid=value.isdecimal() and low<=int(value)<=high
                with self.subTest(key=key,value=value):
                    self.assertEqual(self.target(data),valid)
                    if valid:cfg.parse(data)
                    else:
                        with self.assertRaises(ValueError):cfg.parse(data)
            data=base+(key.encode()+b'='+str(low).encode()+b'\n')*2
            self.assertFalse(self.target(data))
            with self.assertRaises(ValueError):cfg.parse(data)

    def test_upload_mode_parity(self):
        cfg.migrate(self.root);base=(self.private/'firmftp.ini').read_bytes()
        for mode in (b'staged',b'direct',b'',b'DIRECT',b'unknown'):
            data=base+b'upload_mode='+mode+b'\n';valid=mode in (b'staged',b'direct')
            self.assertEqual(self.target(data),valid)
            if valid:cfg.parse(data)
            else:
                with self.assertRaises(ValueError):cfg.parse(data)
        data=base+b'upload_mode=direct\nupload_mode=staged\n'
        self.assertFalse(self.target(data))
        with self.assertRaises(ValueError):cfg.parse(data)
    def test_named_timezone(self):
        from firmftp_config import parse
        base = cfg.DEFAULTS.encode().replace(b'username=\n', b'username=user\n').replace(b'password=\n', b'password=test\n').replace(b'timezone=\n', b'')
        for name in (b'America/Los_Angeles', b'Etc/UTC', b''):
            data = base + b'timezone=' + name + b'\n'
            parse(data)
            self.assertTrue(self.target(data))
        for name in (b'../Etc/UTC', b'America/Missing', b'America/Los Angeles'):
            with self.assertRaises(ValueError):
                parse(base + b'timezone=' + name + b'\n')
            self.assertFalse(self.target(base + b'timezone=' + name + b'\n'))

    def test_timezone_offset_parity(self):
        cfg.migrate(self.root);base=(self.private/'firmftp.ini').read_bytes()
        for value,valid in ((b'0',True),(b'-420',True),(b'840',True),(b'-840',True),(b'841',False),(b'-841',False),(b'',False),(b'+60',False),(b'1.5',False),(b'9999999999999999999',False)):
            data=base+b'timezone_offset_minutes='+value+b'\n'
            self.assertEqual(self.target(data),valid)
            if valid:cfg.parse(data)
            else:
                with self.assertRaises(ValueError):cfg.parse(data)
        data=base+b'timezone_offset_minutes=0\ntimezone_offset_minutes=0\n'
        self.assertFalse(self.target(data))
        with self.assertRaises(ValueError):cfg.parse(data)
    def test_parser_parity_and_invalid_inputs(self):
        cfg.migrate(self.root);base=(self.private/'firmftp.ini').read_bytes()
        cases=[base,base.replace(b'\n',b'\r\n'),base.replace(b'allow_writes=1\n',b''),base.replace(b'ssid=Cafe #=',b'ssid=Caf\xc3\xa9'),base.replace(b'ssid=Cafe #=',b'scan_ssid_hex=00ff'),base.replace(b'wifi_passphrase= passphrase #= ',b'wifi_pmk='+b'ab'*32),cfg.DEFAULTS.encode(),b'',b'x'*1537]
        for key in (b'schema',b'firmware_profile',b'ssid',b'wifi_passphrase',b'mode',b'username',b'password',b'port',b'passive_first',b'passive_last',b'max_sessions'):
            line=next(x for x in base.splitlines() if x.startswith(key+b'='));cases += [base+line+b'\n',base.replace(line+b'\n',b'')]
        for extra in (b'unlocked=1\n',b'wifi_pmk='+b'ff'*32+b'\n',b'scan_ssid_hex=4142\n',b'wifi_auth=passphrase\n',b'#'+b'x'*128+b'\n'):
            cases.append(base+extra)
        cases += [base.replace(b'Caf',b'C\x00f'),base.replace(b'Caf',b'C\xfff'),base.replace(b'passphrase #=',b'bad\rinput'),base.replace(b'allow_writes=1',b'allow_writes=2')]
        for data in cases:
            try:cfg.parse(data);ok=True
            except ValueError:ok=False
            self.assertEqual(self.target(data),ok)
    def test_logging_settings_and_alias_parity(self):
        cfg.migrate(self.root);base=(self.private/'firmftp.ini').read_bytes().replace(b'allow_log_write=1\n',b'')
        for key in (b'log_display_level',b'log_file_level'):
            for level in (b'error',b'warn',b'info',b'debug',b'',b'trace',b'INFO'):
                for legacy_first in (True,False):
                    specific=key+b'='+level+b'\n';legacy=b'log_level=warn\n'
                    data=base+(legacy+specific if legacy_first else specific+legacy)
                    valid=level in (b'error',b'warn',b'info',b'debug')
                    self.assertEqual(self.target(data),valid)
                    if valid:cfg.parse(data)
                    else:
                        with self.assertRaises(ValueError):cfg.parse(data)
            data=base+(key+b'=info\n')*2
            self.assertFalse(self.target(data))
            with self.assertRaises(ValueError):cfg.parse(data)
        for level in (b'error',b'warn',b'info',b'debug'):
            for enabled in (b'0',b'1'):
                data=base+b'log_level='+level+b'\nlog_file='+enabled+b'\n'
                self.assertTrue(self.target(data));cfg.parse(data)
        for extra in (b'log_level=trace\n',b'log_level=\n',b'log_file=2\n',b'log_level=info\nlog_level=debug\n',b'log_file=1\nallow_log_write=1\n'):
            data=base+extra;self.assertFalse(self.target(data))
            with self.assertRaises(ValueError):cfg.parse(data)
        self.assertTrue(self.target(base));cfg.parse(base)
    def test_scrollback_bytes_parity(self):
        cfg.migrate(self.root);base=(self.private/'firmftp.ini').read_bytes()
        for value in (b'1650',b'196608',b'8388608',b'0',b'1649',b'8388609',b'4294968946',b'-1',b'',b' 1650',b'1650x'):
            data=base+b'log_scrollback_bytes='+value+b'\n'
            try:cfg.parse(data);ok=True
            except ValueError:ok=False
            self.assertEqual(self.target(data),ok)
        data=base+b'log_scrollback_bytes=1650\nlog_scrollback_bytes=1650\n'
        self.assertFalse(self.target(data))
        with self.assertRaises(ValueError):cfg.parse(data)
    def test_plaintext_migration_preserves_inputs_and_existing_destination(self):
        originals={p.name:p.read_bytes() for p in self.private.iterdir()}
        self.assertTrue(cfg.migrate(self.root));dest=self.private/'firmftp.ini';data=dest.read_bytes();values=cfg.parse(data)
        self.assertEqual(values[b'wifi_passphrase'],b' passphrase #= ');self.assertEqual(values[b'password'],b' test #= password ')
        self.assertEqual(values[b'allow_writes'],b'1');self.assertTrue(self.target(data));self.assertFalse(cfg.migrate(self.root))
        for name,value in originals.items():self.assertEqual((self.private/name).read_bytes(),value)
        dest.write_bytes(data.replace(b'port=2121',b'port=2122'));self.assertFalse(cfg.migrate(self.root));self.assertIn(b'port=2122',dest.read_bytes())
    def test_legacy_key_migration_checks_binding_and_digest(self):
        (self.private/'m3.ini').write_bytes(self.wifi.replace(b'passphrase',b'auth_file'))
        pool=make_material(b'Cafe #=',b'password');auth=self.private/'m3-auth.bin';auth.write_bytes(pool)
        self.assertTrue(cfg.migrate(self.root));dest=self.private/'firmftp.ini';values=cfg.parse(dest.read_bytes())
        self.assertEqual(bytes.fromhex(values[b'wifi_pmk'].decode()),pool[60:92]);self.assertTrue(self.target(dest.read_bytes()));dest.unlink()
        auth.write_bytes(make_material(b'wrong AP',b'password'))
        with self.assertRaises(ValueError):cfg.migrate(self.root)
        self.assertFalse(dest.exists());auth.write_bytes(pool[:-1]+bytes([pool[-1]^1]))
        with self.assertRaises(ValueError):cfg.migrate(self.root)
    def test_write_failure_and_symlink_are_safe(self):
        dest=self.private/'firmftp.ini'
        with patch.object(cfg.os,'fsync',side_effect=OSError('injected')),self.assertRaises(OSError):cfg.migrate(self.root)
        self.assertFalse(dest.exists());outside=self.root/'outside';outside.write_bytes(b'preserve');dest.symlink_to(outside)
        with self.assertRaises(ValueError):cfg.migrate(self.root)
        self.assertEqual(outside.read_bytes(),b'preserve')
    def test_unified_bundle_deployment_requires_valid_reused_configuration(self):
        cfg.migrate(self.root);dest=self.private/'firmftp.ini';before=dest.read_bytes()+b'export_root=sd:/ftp/\n';dest.write_bytes(before)
        bundle=self.root/'bundle';(bundle/'sd/3ds/firmftp').mkdir(parents=True)
        files={'sd/3ds/firmftp/firmftp.ini':cfg.DEFAULTS.encode(),'sd/3ds/firmftp/m0-test.bin':b'fixture','firmftp-m5.firm':b'payload'}
        for name,data in files.items():(bundle/name).write_bytes(data)
        m={'milestone':'m5','runtime_config':'firmftp-v1','build_id':'m5-debug-test','bundle_files':{k:hashlib.sha256(v).hexdigest() for k,v in files.items()}}
        (bundle/'manifest.json').write_text(json.dumps(m));prepare(bundle,self.root,reuse_config=True)
        self.assertEqual(dest.read_bytes(),before)
        dest.write_bytes(b'schema=bad\n')
        with self.assertRaises(ValueError):prepare(bundle,self.root,reuse_config=True)
    def test_timezone_bundle_deployment(self):
        cfg.migrate(self.root)
        before = (self.private/'firmftp.ini').read_bytes()
        bundle = self.root/'timezone-bundle'
        zone = 'sd/3ds/firmftp/zoneinfo/2026f/Etc/UTC'
        files = {'sd/3ds/firmftp/firmftp.ini': cfg.DEFAULTS.encode(),
                 'firmftp.firm': b'payload', zone: b'synthetic TZif fixture'}
        for name, data in files.items():
            path = bundle/name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        manifest = {'product':'firmftp', 'startup_fixture':False,
                    'runtime_config':'firmftp-v1', 'fixed_sd_root':True,
                    'build_id':'firmftp-debug-test', 'timezone_database':{'version':'2026f'},
                    'bundle_files':{name:hashlib.sha256(data).hexdigest() for name,data in files.items()}}
        (bundle/'manifest.json').write_text(json.dumps(manifest))
        prepare(bundle, self.root, reuse_config=True, keep_old=True)
        self.assertEqual((self.root/zone[3:]).read_bytes(), files[zone])
        self.assertEqual((self.private/'firmftp.ini').read_bytes(), before)
        (self.root/zone[3:]).write_bytes(b'operator file')
        with self.assertRaises(ValueError):
            prepare(bundle, self.root, reuse_config=True, keep_old=True)
        self.assertEqual((self.root/zone[3:]).read_bytes(), b'operator file')

    def test_embedded_timezone_bundle_needs_no_sd_database(self):
        cfg.migrate(self.root)
        before = (self.private/'firmftp.ini').read_bytes()
        bundle = self.root/'embedded-timezone-bundle'
        files = {'sd/3ds/firmftp/firmftp.ini': cfg.DEFAULTS.encode(),
                 'firmftp.firm': b'embedded TZif payload'}
        for name, data in files.items():
            path = bundle/name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        manifest = {'product':'firmftp', 'startup_fixture':False,
                    'runtime_config':'firmftp-v1', 'fixed_sd_root':True,
                    'build_id':'firmftp-debug-test',
                    'timezone_database':{'version':'2026f', 'storage':'embedded'},
                    'bundle_files':{name:hashlib.sha256(data).hexdigest() for name,data in files.items()}}
        (bundle/'manifest.json').write_text(json.dumps(manifest))
        prepare(bundle, self.root, reuse_config=True, keep_old=True)
        self.assertFalse((self.private/'zoneinfo').exists())
        self.assertEqual((self.private/'firmftp.ini').read_bytes(), before)
        # An old deployment's private/rollback contents must not be swept up.
        legacy = self.private/'zoneinfo/2026f/Etc/UTC'
        legacy.parent.mkdir(parents=True)
        legacy.write_bytes(b'old rollback data')
        prepare(bundle, self.root, reuse_config=True, keep_old=True)
        self.assertEqual(legacy.read_bytes(), b'old rollback data')
        manifest['timezone_database']['storage'] = 'unknown'
        (bundle/'manifest.json').write_text(json.dumps(manifest))
        with self.assertRaisesRegex(ValueError, 'timezone storage'):
            prepare(bundle, self.root, reuse_config=True, keep_old=True)

    def test_stable_payload_name_and_configuration(self):
        cfg.migrate(self.root);dest=self.private/'firmftp.ini';before=dest.read_bytes()+b'export_root=sd:/ftp/\n';dest.write_bytes(before)
        bundle=self.root/'bundle';(bundle/'sd/3ds/firmftp').mkdir(parents=True)
        files={'sd/3ds/firmftp/firmftp.ini':cfg.DEFAULTS.encode(),'firmftp.firm':b'payload'}
        for name,data in files.items():(bundle/name).write_bytes(data)
        m={'milestone':'m6','startup_fixture':False,'runtime_config':'firmftp-v1','build_id':'firmftp-debug-test','bundle_files':{k:hashlib.sha256(v).hexdigest() for k,v in files.items()}}
        (bundle/'manifest.json').write_text(json.dumps(m));prepare(bundle,self.root,reuse_config=True)
        self.assertEqual(dest.read_bytes(),before)
        self.assertFalse((self.private/"m0-test.bin").exists())
        # Current bundles identify the product; archived m6 bundles above still work.
        del m['milestone'];m['product']='firmftp'
        (bundle/'manifest.json').write_text(json.dumps(m));prepare(bundle,self.root,reuse_config=True)
        self.assertEqual(dest.read_bytes(),before)
        self.assertEqual((self.root/'luma/payloads/firmftp-debug-test.firm').read_bytes(),b'payload')
        custom=before.replace(b'sd:/ftp/',b'sd:/Shared files/Nested/')
        dest.write_bytes(custom)
        with self.assertRaises(ValueError):prepare(bundle,self.root,reuse_config=True)
        self.assertFalse((self.root/'Shared files').exists())
        m['configurable_export_root']=True;(bundle/'manifest.json').write_text(json.dumps(m))
        with self.assertRaisesRegex(ValueError,'does not exist'):prepare(bundle,self.root,reuse_config=True)
        self.assertFalse((self.root/'Shared files').exists())
        (self.root/'Shared files/Nested').mkdir(parents=True)
        prepare(bundle,self.root,reuse_config=True)
        self.assertTrue((self.root/'Shared files/Nested').is_dir());self.assertEqual(dest.read_bytes(),custom)
        (self.root/'Alias').symlink_to(self.root/'Shared files',target_is_directory=True)
        dest.write_bytes(before.replace(b'sd:/ftp/',b'sd:/Alias/Nested/'))
        with self.assertRaises(ValueError):prepare(bundle,self.root,reuse_config=True)
        dest.write_bytes(b'schema=bad\n')
        with self.assertRaises(ValueError):prepare(bundle,self.root,reuse_config=True)
    def test_deploy_omitted_root_requires_default_capability(self):
        cfg.migrate(self.root);dest=self.private/'firmftp.ini'
        omitted=dest.read_bytes().replace(b'export_root=sd:/ftp/\n',b'')
        dest.write_bytes(omitted)
        bundle=self.root/'bundle';(bundle/'sd/3ds/firmftp').mkdir(parents=True)
        files={'sd/3ds/firmftp/firmftp.ini':cfg.DEFAULTS.encode(),'firmftp.firm':b'payload'}
        for name,data in files.items():(bundle/name).write_bytes(data)
        manifest={'product':'firmftp','startup_fixture':False,'runtime_config':'firmftp-v1',
                  'configurable_export_root':True,'build_id':'firmftp-debug-test',
                  'bundle_files':{k:hashlib.sha256(v).hexdigest() for k,v in files.items()}}
        manifest_path=bundle/'manifest.json'
        manifest_path.write_text(json.dumps(manifest))
        payload=self.root/'luma/payloads/firmftp-debug-test.firm'
        with self.assertRaisesRegex(ValueError,'older payload'):prepare(bundle,self.root,reuse_config=True)
        self.assertFalse(payload.exists())
        manifest['default_export_root']='sd:/'
        manifest_path.write_text(json.dumps(manifest))
        prepare(bundle,self.root,reuse_config=True)
        self.assertEqual(dest.read_bytes(),omitted)
        self.assertEqual(payload.read_bytes(),b'payload')
        payload.unlink()
        for root in (b'',b'sd:/Missing/',b'sd:/../',b'sd:/ambiguous/'):
            data=omitted+b'export_root='+root+b'\n';dest.write_bytes(data)
            # Simulate two case-folding matches even on case-insensitive hosts.
            from export_root import directory as real_directory
            def checked_directory(sd,value):
                if value=='sd:/ambiguous/':
                    with patch.object(Path,'iterdir',return_value=iter([sd/'Ambiguous',sd/'AMBIGUOUS'])):
                        return real_directory(sd,value)
                return real_directory(sd,value)
            with patch('export_root.directory',side_effect=checked_directory),self.assertRaises(ValueError):
                prepare(bundle,self.root,reuse_config=True)
            self.assertFalse(payload.exists())
            self.assertEqual(dest.read_bytes(),data)
            self.assertFalse((self.root/'Missing').exists())

    def test_deploy_fixed_sd_ignores_legacy_root(self):
        cfg.migrate(self.root);dest=self.private/'firmftp.ini'
        base=dest.read_bytes()
        bundle=self.root/'bundle';(bundle/'sd/3ds/firmftp').mkdir(parents=True)
        files={'sd/3ds/firmftp/firmftp.ini':cfg.DEFAULTS.encode(),'firmftp.firm':b'payload'}
        for name,data in files.items():(bundle/name).write_bytes(data)
        manifest={'product':'firmftp','startup_fixture':False,'runtime_config':'firmftp-v1',
                  'fixed_sd_root':True,'configurable_export_root':False,'build_id':'firmftp-debug-test',
                  'bundle_files':{k:hashlib.sha256(v).hexdigest() for k,v in files.items()}}
        (bundle/'manifest.json').write_text(json.dumps(manifest))
        for value in (b'',b'sd:/Missing/',b'nand:/',b'sd:/../'):
            data=base+b'export_root='+value+b'\n';dest.write_bytes(data)
            prepare(bundle,self.root,reuse_config=True)
            self.assertEqual(dest.read_bytes(),data)
        self.assertFalse((self.root/'Missing').exists())

    def test_public_template_and_source_exclusion(self):
        import build
        self.assertEqual((ROOT/'config/firmftp.ini').read_text(),cfg.DEFAULTS)
        self.assertTrue(self.target(cfg.DEFAULTS.encode()))
        (self.root/'source').mkdir();(self.root/'source/firmftp.ini').write_text('private sentinel')
        with patch.object(build,'ROOT',self.root),self.assertRaisesRegex(RuntimeError,'Private console inputs'):build.source_files()
