import contextlib
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import configure_wifi as tool
from firmftp_config import parse


BASE = (
    b'# Keep this comment\r\nschema=firmftp-v1\r\nexport_root=sd:/ftp/\r\n'
    b'mode=ftp\r\nusername=test\r\npassword= ftp #= secret \r\n'
    b'port=2121\r\npassive_first=50010\r\npassive_last=50073\r\nmax_sessions=4\r\n'
    b'ssid=old\r\nwifi_pmk=' + b'01' * 32 + b'\r\n'
    b'ip_mode=static\r\nip_address=192.0.2.42\r\nip_netmask=255.255.255.0\r\n'
    b'log_file=1\r\n'
)


class ConfigureWifi(unittest.TestCase):
    def test_switch_modes_preserves_unrelated_bytes(self):
        data = BASE
        for mode in ('wep', 'wpa-tkip', 'wpa-aes', 'wep', 'wpa2-aes', 'wpa2-tkip'):
            data = tool.updated_config(data, mode, 'Café #= ', ' test key #= ')
            values = parse(data)
            self.assertEqual(values[b'ssid'], 'Café #= '.encode())
            self.assertEqual(values[b'wifi_security'], mode.encode())
            for line in BASE.splitlines(keepends=True):
                if line.partition(b'=')[0] not in tool.WIFI_KEYS:
                    self.assertIn(line, data)
            self.assertNotIn(b'wifi_pmk=', data)
            if mode == 'wep':
                self.assertEqual(values[b'wifi_wep_key_hex'], b' test key #= '.hex().encode())
                self.assertNotIn(b'wifi_passphrase=', data)
            else:
                self.assertEqual(values[b'wifi_passphrase'], b' test key #= ')
                self.assertNotIn(b'wifi_wep_', data)

    def test_wep_encodings_and_leading_zero(self):
        for length in (5, 13, 16):
            key = '0' + 'a' * (length - 1)
            self.assertEqual(tool.wep_hex(key, 'ascii'), key.encode().hex().encode())
            key = '00' + 'AB' * (length - 1)
            self.assertEqual(tool.wep_hex(key, 'hex'), key.lower().encode())
        for key, encoding in [('bad', 'ascii'), ('é' * 13, 'ascii'),
                              ('G' * 26, 'hex'), (' ' * 26, 'hex'),
                              ('a' * 13, 'auto')]:
            with self.assertRaises(ValueError):
                tool.wep_hex(key, encoding)

    def test_dhcp_clears_static_fields_and_hex_ssid(self):
        original = BASE.replace(b'ssid=old', b'scan_ssid_hex=6f6c64')
        data = tool.updated_config(original, 'wpa-aes', 'new', 'password', dhcp=True)
        values = parse(data)
        self.assertEqual(values[b'ip_mode'], b'dhcp')
        self.assertFalse({b'ip_address', b'ip_netmask', b'ip_gateway', b'scan_ssid_hex'} & values.keys())

    def test_invalid_inputs_do_not_echo_secrets(self):
        for ssid, key in [('x\npassword=oops', 'password'), ('x' * 33, 'password'),
                          ('x', 'secret\nlog_file=0'), ('x', 'sëcret secret')]:
            with self.assertRaises(ValueError) as caught:
                tool.updated_config(BASE, 'wpa-tkip', ssid, key)
            self.assertNotIn(key, str(caught.exception))
            self.assertNotIn(ssid if len(ssid) > 1 else 'unused', str(caught.exception))

    def test_replace_and_failure_cleanup(self):
        replacement = tool.updated_config(BASE, 'wpa-tkip', 'new', 'password')
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'firmftp.ini'
            for failing_call in ('os.fsync', 'os.replace'):
                path.write_bytes(BASE)
                with patch('configure_wifi.' + failing_call, side_effect=OSError('injected')):
                    with self.assertRaises(OSError):
                        tool.apply_config(path, BASE, replacement)
                self.assertEqual(path.read_bytes(), BASE)
                self.assertEqual(list(path.parent.iterdir()), [path])
            path.write_bytes(BASE + b'# concurrent edit\r\n')
            with self.assertRaises(ValueError):
                tool.apply_config(path, BASE, replacement)
            self.assertTrue(path.read_bytes().endswith(b'# concurrent edit\r\n'))
            path.write_bytes(BASE)
            tool.apply_config(path, BASE, replacement)
            self.assertEqual(path.read_bytes(), replacement)
            self.assertEqual(list(path.parent.iterdir()), [path])

    def test_symlink_refused(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'luma/payloads').mkdir(parents=True)
            (root / '3ds').symlink_to(root / 'luma', target_is_directory=True)
            with self.assertRaises(ValueError):
                tool.config_path(root)

    def test_noninteractive_refused(self):
        output = io.StringIO()
        with patch('sys.stdin.isatty', return_value=False), contextlib.redirect_stderr(output):
            self.assertEqual(tool.main(['--sd-root', '/unused']), 1)
        self.assertIn('interactive terminal', output.getvalue())

    def test_prompt_flow_and_mismatched_password(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'luma/payloads').mkdir(parents=True)
            (root / '3ds/firmftp').mkdir(parents=True)
            path = root / '3ds/firmftp/firmftp.ini'
            for repeat, status in [('different', 1), ('private test', 0)]:
                path.write_bytes(BASE)
                output = io.StringIO()
                with patch('sys.stdin.isatty', return_value=True), \
                     patch('getpass.getpass', side_effect=['private network', 'private test', repeat]), \
                     contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
                    self.assertEqual(tool.main(['--sd-root', directory, '--security', 'wpa-tkip']), status)
                self.assertNotIn('private network', output.getvalue())
                self.assertNotIn('private test', output.getvalue())
                if status:
                    self.assertEqual(path.read_bytes(), BASE)
                else:
                    self.assertEqual(parse(path.read_bytes())[b'wifi_security'], b'wpa-tkip')


if __name__ == '__main__':
    unittest.main()
