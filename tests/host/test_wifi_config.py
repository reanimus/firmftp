import subprocess
import unittest
from build import ROOT
from wifi_config import parse, ssid_setting

BASE = b'schema=m3-preflight-v1\nexport_root=sd:/ftp/\nfirmware_profile=ar6014-nwm-11264\n'


class WifiConfigTests(unittest.TestCase):
    def compare(self, data, expected):
        result = subprocess.check_output([str(ROOT/'build/host/test-wifi_config'),
                                          '--parse-public-fixture'], input=data)
        if expected is None:
            self.assertEqual(result, b'\x01')
            with self.assertRaises(ValueError):
                parse(data, 'm3-preflight-v1')
        else:
            values, ssid = parse(data, 'm3-preflight-v1')
            self.assertEqual(ssid, expected)
            self.assertEqual(result, bytes((0, int(values.get('allow_log_write', '0')), int(values.get('wifi_auth')=='passphrase'), len(ssid)))+ssid)

    def test_target_host_agree_on_literal_bytes_and_boundaries(self):
        for ssid in (b' ', b'IEEE', b' #=\\" literal ', b'a'*32,
                     'Café 🎮'.encode(), 'é'*16, '\U0010ffff'):
            if isinstance(ssid, str): ssid = ssid.encode()
            with self.subTest(ssid=ssid):
                self.compare(BASE+b'ssid='+ssid+b'\r\nallow_log_write=1', ssid)
                self.compare(BASE+b'scan_ssid_hex='+ssid.hex().encode(), ssid)
        for raw in (b'\0\xff\n\x7f', bytes(range(32))):
            self.compare(BASE+ssid_setting(raw), raw)
        for scalar in (0x80, 0x7ff, 0x800, 0xd7ff, 0xe000, 0xffff, 0x10000, 0x10ffff):
            ssid=chr(scalar).encode(); self.compare(BASE+b'ssid='+ssid, ssid)

    def test_target_host_agree_on_malformed_and_ambiguous_inputs(self):
        invalid = [b'', b'a'*33, 'é'.encode()*17, b'\0', b'\rX', b'X\ninvalid',
                   b'\t', b'\x7f', b'\x80', b'\xc0\x80', b'\xc1\xbf', b'\xc2',
                   b'\xe0\x9f\xbf', b'\xed\xa0\x80', b'\xf0\x8f\xbf\xbf',
                   b'\xf4\x90\x80\x80', b'\xf5\x80\x80\x80', b'\xff']
        for value in invalid:
            self.compare(BASE+b'ssid='+value, None)
        for suffix in (b'ssid=IEEE\nssid=IEEE', b'ssid=IEEE\nscan_ssid_hex=49454545',
                       b'scan_ssid_hex=\nssid=IEEE', b'ssid=\nscan_ssid_hex=49454545',
                       b'ssid=IEEE\nunknown=1', b'scan_ssid_hex=0', b'scan_ssid_hex=gg'):
            self.compare(BASE+suffix, None)
        self.compare(b'#'+b'x'*511+b'\n', None)
        self.compare(BASE+b'ssid=IEEE\n#'+b'\xff', None)

    def test_auth_selection_is_explicit_and_bounded(self):
        for mode in (b'passphrase', b'auth_file'):
            self.compare(BASE+b'ssid=IEEE\nwifi_auth='+mode, b'IEEE')
        for suffix in (b'', b'unknown', b'passphrase\nwifi_auth=auth_file'):
            self.compare(BASE+b'ssid=IEEE\nwifi_auth='+suffix, None)
        with self.assertRaises(ValueError):
            parse(BASE.replace(b'm3-preflight-v1', b'm2-v1')+b'ssid=IEEE\nwifi_auth=passphrase','m2-v1')

    def test_serialization_and_errors_do_not_echo_private_values(self):
        for ssid in (b' room #= ', 'Café 🎮'.encode(), b'\xff\x00'):
            encoded=ssid_setting(ssid)
            self.compare(BASE+encoded+b'\n', ssid)
        self.assertEqual(ssid_setting(b'IEEE'), b'ssid=IEEE')
        for suffix in (b'ssid=PRIVATE\nssid=PRIVATE', b'ssid=PRIVATE\xff', b'password=PRIVATE'):
            with self.assertRaises(ValueError) as cm:
                parse(BASE+suffix, 'm3-preflight-v1')
            self.assertNotIn('PRIVATE', str(cm.exception))
