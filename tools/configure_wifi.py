#!/usr/bin/env python3
"""Replace Wi-Fi settings in an existing SD INI using private terminal prompts.

Other settings, including IPv4 configuration, are preserved unless --dhcp is
selected. Credentials are never accepted as command-line arguments or backed up.
"""
import argparse
import getpass
import os
from pathlib import Path
import sys
import tempfile
import warnings

from firmftp_config import MAX_BYTES, bounded_read, parse
from prepare_sd import safe_path


SECURITY_MODES = ('wpa-tkip', 'wpa-aes', 'wep', 'wpa2-aes', 'wpa2-tkip')
WIFI_KEYS = {
    b'ssid', b'scan_ssid_hex', b'wifi_security', b'wifi_passphrase', b'wifi_pmk',
    b'wifi_wep_key_hex', b'wifi_wep_key_index', b'wifi_wep_auth',
}
IP_KEYS = {b'ip_mode', b'ip_address', b'ip_netmask', b'ip_gateway'}


def ascii_bytes(value, description):
    try:
        return value.encode('ascii')
    except UnicodeError:
        raise ValueError(description + ' must use ASCII characters') from None


def wep_hex(key, encoding):
    """Encode literal WEP key bytes; vendor-specific passphrase derivation is absent."""
    data = ascii_bytes(key, 'WEP key')
    if encoding == 'ascii':
        if len(data) not in (5, 13, 16) or any(c < 32 or c > 126 for c in data):
            raise ValueError('WEP ASCII key must contain exactly 5, 13 or 16 printable characters')
        return data.hex().encode('ascii')
    if (encoding != 'hex' or len(data) not in (10, 26, 32)
            or any(c not in b'0123456789abcdefABCDEF' for c in data)):
        raise ValueError('WEP hex key must contain exactly 10, 26 or 32 hex digits')
    return data.lower()


def updated_config(original, security, ssid, key, *, wep_encoding='ascii',
                   wep_index='0', wep_auth='open', dhcp=False):
    """Validate both configurations and retain unrelated lines byte-for-byte."""
    parse(original)
    if security not in SECURITY_MODES:
        raise ValueError('Unsupported Wi-Fi security mode')
    try:
        ssid_bytes = ssid.encode('utf-8')
    except UnicodeError:
        raise ValueError('SSID must be valid UTF-8') from None
    if not 1 <= len(ssid_bytes) <= 32 or any(c < 32 or c == 127 for c in ssid_bytes):
        raise ValueError('SSID must contain 1..32 UTF-8 bytes without control characters')
    settings = [(b'ssid', ssid_bytes), (b'wifi_security', security.encode('ascii'))]
    if security == 'wep':
        if wep_index not in ('0', '1', '2', '3') or wep_auth not in ('open', 'shared'):
            raise ValueError('Invalid WEP slot or authentication mode')
        settings += [
            (b'wifi_wep_key_hex', wep_hex(key, wep_encoding)),
            (b'wifi_wep_key_index', wep_index.encode('ascii')),
            (b'wifi_wep_auth', wep_auth.encode('ascii')),
        ]
    else:
        settings.append((b'wifi_passphrase', ascii_bytes(key, 'WPA passphrase')))
    removed = WIFI_KEYS | (IP_KEYS if dhcp else set())
    kept = []
    for line in original.splitlines(keepends=True):
        if line.rstrip(b'\r\n').partition(b'=')[0] not in removed:
            kept.append(line)
    newline = b'\r\n' if b'\r\n' in original else b'\n'
    data = b''.join(kept)
    if data and not data.endswith(b'\n'):
        data += newline
    if dhcp:
        settings.append((b'ip_mode', b'dhcp'))
    data += b''.join(name + b'=' + value + newline for name, value in settings)
    parse(data)
    return data


def config_path(sd_root):
    if sd_root.is_symlink():
        raise ValueError('SD root must not be a symlink')
    root = sd_root.resolve(strict=True)
    if root in (Path(root.anchor), Path.home()) or not safe_path(root, 'luma/payloads').is_dir():
        raise ValueError('Select the SD root containing luma/payloads')
    return safe_path(root, '3ds/firmftp/firmftp.ini')


def apply_config(path, original, replacement):
    """Sync and verify a sibling temporary file before replacing the existing INI.

    Refuse concurrent edits. This is not a power-loss atomicity guarantee on FAT;
    the operator must still eject normally. No persistent credential backup is made.
    """
    parse(replacement)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(mode='wb', prefix='.firmftp-wifi-',
                                         suffix='.tmp', dir=path.parent,
                                         delete=False) as output:
            temporary = Path(output.name)
            if output.write(replacement) != len(replacement):
                raise OSError('Short configuration write')
            output.flush()
            os.fsync(output.fileno())
        if temporary.read_bytes() != replacement:
            raise OSError('Temporary configuration readback failed')
        if path.is_symlink() or bounded_read(path, MAX_BYTES) != original:
            raise ValueError('Configuration changed while prompting; rerun the script')
        os.replace(temporary, path)
        temporary = None
        if path.read_bytes() != replacement:
            raise OSError('Configuration readback failed after replacement')
    finally:
        if temporary is not None:
            temporary.unlink()


def hidden(prompt):
    # getpass otherwise falls back to echoing when terminal echo control fails.
    with warnings.catch_warnings():
        warnings.simplefilter('error', getpass.GetPassWarning)
        return getpass.getpass(prompt)


def prompt_settings(security):
    if security is None:
        print('Security: 1 WPA1/TKIP, 2 WPA1/AES, 3 WEP, 4 WPA2/AES, 5 WPA2/TKIP')
        choice = input('Select 1-5: ')
        if choice not in ('1', '2', '3', '4', '5'):
            raise ValueError('Select a security mode from 1 through 5')
        security = SECURITY_MODES[int(choice) - 1]
    ssid = hidden('Network name (hidden): ')
    options = {}
    if security == 'wep':
        print('WEP-128 uses 13 ASCII characters or 26 hex digits, not an arbitrary passphrase.')
        encoding = input('WEP key format [ascii/hex; default ascii]: ') or 'ascii'
        options['wep_encoding'] = encoding
        options['wep_index'] = input('WEP key slot [0-3; default 0, usually AP key 1]: ') or '0'
        options['wep_auth'] = input('WEP authentication [open/shared; default open]: ') or 'open'
        key = hidden('WEP key (hidden): ')
    else:
        key = hidden('WPA passphrase (hidden): ')
    if hidden('Repeat key/passphrase (hidden): ') != key:
        raise ValueError('The two keys/passphrases did not match')
    return security, ssid, key, options


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sd-root', type=Path, required=True)
    parser.add_argument('--security', choices=SECURITY_MODES,
                        help='Omit to select from a menu')
    parser.add_argument('--dhcp', action='store_true',
                        help='Replace existing IPv4 settings with DHCP; otherwise preserve them')
    args = parser.parse_args(argv)
    try:
        if not sys.stdin.isatty():
            raise ValueError('Run in an interactive terminal; credentials cannot be piped')
        path = config_path(args.sd_root)
        original = bounded_read(path, MAX_BYTES)
        parse(original)
        print('Only Wi-Fi settings will change.' if not args.dhcp
              else 'Wi-Fi settings will change and IPv4 will use DHCP.')
        security, ssid, key, options = prompt_settings(args.security)
        replacement = updated_config(original, security, ssid, key, dhcp=args.dhcp, **options)
        apply_config(path, original, replacement)
        print('Wi-Fi settings saved and verified (' + security + '). Eject normally before launch.')
        return 0
    except (ValueError, OSError, getpass.GetPassWarning) as error:
        # UnicodeError messages can contain input; our validators replace those.
        print('Configuration not completed: ' + str(error), file=sys.stderr)
        return 1
    except (EOFError, KeyboardInterrupt):
        print('\nCancelled.', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
