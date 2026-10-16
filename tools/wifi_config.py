"""Bounded private Wi-Fi config parsing. Errors never include input values."""
import re


def parse(data, schema, *, require_ssid=True):
    if schema not in ('m2-v1', 'm3-preflight-v1') or not 0 < len(data) <= 512:
        raise ValueError('Invalid Wi-Fi configuration size or schema')
    if any(c == 127 or (c < 32 and c not in (10, 13)) for c in data):
        raise ValueError('Invalid Wi-Fi configuration syntax')
    try:
        text = data.decode('utf-8')
    except UnicodeError:
        raise ValueError('Wi-Fi configuration must be valid UTF-8') from None
    values = {}
    for line in text.split('\n'):
        if line.endswith('\r'):
            line = line[:-1]
        if not line or line.startswith('#'):
            continue
        key, sep, value = line.partition('=')
        if len(line.encode('utf-8')) > 96 or not sep or key in values:
            raise ValueError('Invalid or duplicate Wi-Fi configuration entry')
        values[key] = value
    fixed = {'schema': schema, 'export_root': 'sd:/ftp/',
             'firmware_profile': 'ar6014-nwm-11264'}
    forms = set(values) & {'ssid', 'scan_ssid_hex'}
    extra = {'wifi_auth'} if schema == 'm3-preflight-v1' else set()
    if (any(values.get(k) != v for k, v in fixed.items()) or
            set(values) - set(fixed) - {'ssid', 'scan_ssid_hex', 'allow_log_write'} - extra or
            values.get('wifi_auth', 'auth_file') not in ('auth_file', 'passphrase') or
            values.get('allow_log_write', '0') not in ('0', '1') or len(forms) > 1):
        raise ValueError('Unsupported or ambiguous Wi-Fi configuration')
    ssid = b''
    if 'ssid' in forms:
        ssid = values['ssid'].encode('utf-8')
        if b'\r' in ssid or len(ssid) > 32:
            raise ValueError('SSID must be at most 32 UTF-8 bytes without line breaks')
    elif 'scan_ssid_hex' in forms:
        value = values['scan_ssid_hex']
        if not re.fullmatch(r'(?:[0-9a-fA-F]{2}){0,32}', value):
            raise ValueError('Invalid hexadecimal SSID')
        ssid = bytes.fromhex(value)
    if require_ssid and not ssid:
        raise ValueError('A nonempty SSID is required')
    return values, ssid


def ssid_setting(ssid):
    """Prefer literal UTF-8; retain hex for arbitrary/control-containing bytes."""
    if not isinstance(ssid, bytes) or not 1 <= len(ssid) <= 32:
        raise ValueError('SSID must contain 1..32 bytes')
    try:
        ssid.decode('utf-8')
        if all(c >= 32 and c != 127 for c in ssid):
            return b'ssid=' + ssid
    except UnicodeError:
        pass
    return b'scan_ssid_hex=' + ssid.hex().encode('ascii')
