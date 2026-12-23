"""Real TLS validation over a loopback shim for the production raw client."""
import os
from pathlib import Path
import pty
import select
import socket
import ssl
import struct
import subprocess
import tempfile
import threading
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]
HARNESS = ROOT / 'build/host/https-transport'
# The TLS library on its own, for what the one-shot download client never does.
KEY_UPDATE = ROOT / 'build/host/tls-key-update'
TLS13_SUITES = ('TLS_CHACHA20_POLY1305_SHA256', 'TLS_AES_128_GCM_SHA256', 'TLS_AES_256_GCM_SHA384')
# The client offers both. Every certificate and transport check below runs
# under each, because the two versions verify the server in different code.
VERSIONS = (ssl.TLSVersion.TLSv1_3, ssl.TLSVersion.TLSv1_2)


def make_certificates(folder):
    """Create a one-day CA and RSA/ECDSA server certificates signed by it."""
    def openssl(*args):
        subprocess.run(['openssl', *args], cwd=folder, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    openssl('req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-sha256', '-days', '1',
            '-subj', '/CN=firmftp ephemeral test CA', '-keyout', 'ca.key', '-out', 'ca.pem')
    rsa = ('-newkey', 'rsa:2048')
    ecdsa = ('-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:prime256v1')
    for name, hostname, key in [('good', 'github.com', rsa), ('wrong', 'wrong.invalid', rsa),
                                ('good-ec', 'github.com', ecdsa)]:
        openssl('req', *key, '-nodes', '-sha256', '-subj', '/CN=' + hostname,
                '-keyout', name + '.key', '-out', name + '.csr')
        (folder / (name + '.ext')).write_text(
            'basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\n'
            'extendedKeyUsage=serverAuth\nsubjectAltName=DNS:' + hostname +
            ',DNS:release-assets.githubusercontent.com\n')
        openssl('x509', '-req', '-in', name + '.csr', '-CA', 'ca.pem', '-CAkey', 'ca.key',
                '-CAcreateserial', '-days', '1', '-sha256', '-extfile', name + '.ext', '-out', name + '.pem')


class HttpsTransportTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.folder = Path(cls.temp.name)
        make_certificates(cls.folder)

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def exchange(self, expected=True, name='good', offset=0, response=None, redirect=None, trust=None, large=False,
                 version=ssl.TLSVersion.TLSv1_3):
        server = socket.socket()
        server.bind(('127.0.0.1', 0))
        server.listen(2)
        server.settimeout(20)
        port = server.getsockname()[1]
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.minimum_version = version
        context.maximum_version = version
        context.load_cert_chain(self.folder / (name + '.pem'), self.folder / (name + '.key'))
        errors = []
        served = []

        def serve():
            try:
                for request_index in range(2 if redirect and redirect.startswith('https:') and expected else 1):
                    connection, _ = server.accept()
                    connection.settimeout(10)
                    try:
                        with context.wrap_socket(connection, server_side=True) as stream:
                            served.append(stream.version())
                            request = b''
                            while b'\r\n\r\n' not in request and len(request) < 4096:
                                chunk = stream.recv(4096)
                                if not chunk:
                                    break
                                request += chunk
                            if not request:
                                continue
                            if redirect and request_index == 0:
                                answer = ('HTTP/1.1 302 Found\r\nLocation: ' + redirect + '\r\nContent-Length: 0\r\n\r\n').encode()
                            else:
                                answer = response or b'HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello'
                            for start in range(0, len(answer), 7):
                                stream.sendall(answer[start:start+7])
                    except (ssl.SSLError, BrokenPipeError, ConnectionResetError):
                        if expected:
                            raise
                    finally:
                        connection.close()
            except BaseException as error:
                errors.append(error)
            finally:
                server.close()

        thread = threading.Thread(target=serve, daemon=True)
        thread.start()
        env = dict(os.environ)
        subprocess.run([str(HARNESS), str(port),
                        str(trust or self.folder / 'ca.pem'), str(int(time.time()) + offset),
                        ('large' if large else 'success') if expected else 'failure'], check=True, timeout=20, env=env)
        thread.join(22)
        self.assertFalse(thread.is_alive())
        self.assertFalse(errors, errors)
        if expected:
            # The server completed each handshake at the version under test.
            wanted = {ssl.TLSVersion.TLSv1_3: 'TLSv1.3', ssl.TLSVersion.TLSv1_2: 'TLSv1.2'}[version]
            self.assertTrue(served)
            self.assertEqual(set(served), {wanted})

    def each_version(self, **arguments):
        for version in VERSIONS:
            with self.subTest(version=version.name):
                self.exchange(version=version, **arguments)

    def test_verified_fragmented_tls(self):
        self.each_version()

    def test_verified_release_redirect(self):
        self.each_version(redirect='https://release-assets.githubusercontent.com/path?token=123')

    def test_chunked_body(self):
        self.each_version(response=b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nhe\r\n3\r\nllo\r\n0\r\n\r\n')

    def test_download_reuses_heap_scratch_after_redirect(self):
        body = bytes(index % 251 for index in range(8193))
        self.each_version(large=True,
                          redirect='https://release-assets.githubusercontent.com/payload',
                          response=b'HTTP/1.1 200 OK\r\nContent-Length: 8193\r\n\r\n' + body)

    def test_wrong_hostname(self):
        self.each_version(expected=False, name='wrong')

    def test_expired_certificate(self):
        self.each_version(expected=False, offset=3 * 86400)

    def test_future_certificate(self):
        # The certificate was issued moments ago. Two hours is far enough back
        # to make it not yet valid while staying above the updater's clock
        # floor, which is one day before a release date that is never future.
        self.each_version(expected=False, offset=-2 * 3600)

    def test_untrusted_certificate(self):
        self.each_version(expected=False, trust=ROOT / 'config/update-ca.pem')

    def test_truncated_download(self):
        self.each_version(expected=False, response=b'HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nhello')

    def test_http_downgrade(self):
        self.each_version(expected=False, redirect='http://github.com/payload')


class HttpsNegotiationTests(unittest.TestCase):
    """Each offered version, cipher suite and key-exchange group, one at a time.

    Python's ssl module cannot pin a TLS 1.3 suite or an arbitrary group, so
    these cases use the OpenSSL command-line server restricted to exactly one
    choice. The client must then complete a verified download with it and
    report that same choice.
    """

    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.folder = Path(cls.temp.name)
        make_certificates(cls.folder)
        # The -HTTP mode answers "GET /test" with this file's exact bytes.
        (cls.folder / 'test').write_bytes(b'HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello')

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def negotiate(self, negotiated, *restriction, name='good'):
        """Run one download; `negotiated` of None means the client must refuse."""
        probe = socket.socket()
        probe.bind(('127.0.0.1', 0))
        port = probe.getsockname()[1]
        probe.close()
        server = subprocess.Popen(
            ['openssl', 's_server', '-accept', '127.0.0.1:%d' % port, '-cert', name + '.pem',
             '-key', name + '.key', '-HTTP', '-naccept', '1', *restriction],
            cwd=self.folder, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, text=True)
        watchdog = threading.Timer(30, server.kill)
        watchdog.start()
        output = []
        try:
            for line in server.stdout:
                output.append(line)
                if line.startswith('ACCEPT'):
                    break
            else:
                self.fail('OpenSSL test server did not start: ' + ''.join(output))
            command = [str(HARNESS), str(port), str(self.folder / 'ca.pem'), str(int(time.time())),
                       'success' if negotiated else 'failure']
            if negotiated:
                command.append(negotiated)
            result = subprocess.run(command, timeout=20, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, text=True)
            self.assertEqual(result.returncode, 0, result.stdout)
            server.wait(10)
        finally:
            watchdog.cancel()
            if server.poll() is None:
                server.kill()
                server.wait()
            server.stdout.close()

    def test_tls13_cipher_suites(self):
        for suite, name in [('TLS_CHACHA20_POLY1305_SHA256', 'TLS1-3-CHACHA20-POLY1305-SHA256'),
                            ('TLS_AES_128_GCM_SHA256', 'TLS1-3-AES-128-GCM-SHA256'),
                            ('TLS_AES_256_GCM_SHA384', 'TLS1-3-AES-256-GCM-SHA384')]:
            with self.subTest(suite=suite):
                self.negotiate('TLSv1.3 ' + name, '-tls1_3', '-ciphersuites', suite)

    def test_tls12_cipher_suites(self):
        for certificate, authentication in [('good', 'RSA'), ('good-ec', 'ECDSA')]:
            for suite, name in [('CHACHA20-POLY1305', 'CHACHA20-POLY1305-SHA256'),
                                ('AES128-GCM-SHA256', 'AES-128-GCM-SHA256'),
                                ('AES256-GCM-SHA384', 'AES-256-GCM-SHA384')]:
                with self.subTest(suite=suite, certificate=certificate):
                    self.negotiate('TLSv1.2 TLS-ECDHE-' + authentication + '-WITH-' + name,
                                   '-tls1_2', '-cipher', 'ECDHE-' + authentication + '-' + suite,
                                   name=certificate)

    def test_key_exchange_groups(self):
        # A TLS 1.3 server limited to a group other than the first one makes
        # the client repeat its hello with a new key share.
        for group in ('X25519', 'prime256v1', 'secp384r1'):
            with self.subTest(group=group, version='TLSv1.3'):
                self.negotiate('TLSv1.3 TLS1-3-AES-128-GCM-SHA256', '-tls1_3',
                               '-ciphersuites', 'TLS_AES_128_GCM_SHA256', '-groups', group)
            with self.subTest(group=group, version='TLSv1.2'):
                self.negotiate('TLSv1.2 TLS-ECDHE-RSA-WITH-AES-128-GCM-SHA256', '-tls1_2',
                               '-cipher', 'ECDHE-RSA-AES128-GCM-SHA256', '-groups', group)

    def test_ecdsa_certificate_with_tls13(self):
        self.negotiate('TLSv1.3 TLS1-3-AES-256-GCM-SHA384', '-tls1_3',
                       '-ciphersuites', 'TLS_AES_256_GCM_SHA384', name='good-ec')

    def test_client_preference(self):
        # Without a server-side order the client's first choice wins: the
        # newest protocol, and ChaCha20-Poly1305 within each version.
        self.negotiate('TLSv1.3 TLS1-3-CHACHA20-POLY1305-SHA256')
        self.negotiate('TLSv1.2 TLS-ECDHE-RSA-WITH-CHACHA20-POLY1305-SHA256', '-tls1_2')

    def test_refuses_choices_it_does_not_offer(self):
        with self.subTest(case='TLS 1.2 without an AEAD cipher'):
            self.negotiate(None, '-tls1_2', '-cipher', 'ECDHE-RSA-AES128-SHA256')
        with self.subTest(case='TLS 1.2 without forward secrecy'):
            self.negotiate(None, '-tls1_2', '-cipher', 'AES128-GCM-SHA256')
        with self.subTest(case='group outside the offered set'):
            self.negotiate(None, '-tls1_3', '-groups', 'secp521r1')

    def test_refuses_sha1_signatures(self):
        # Security level 0 lets this server sign its key exchange with SHA-1
        # if a client will take it. The first case shows the server works at
        # that level; the client offers no SHA-1 algorithm, so the second
        # finds nothing in common.
        relaxed = ('-tls1_2', '-cipher', 'ECDHE-RSA-AES128-GCM-SHA256:@SECLEVEL=0')
        self.negotiate('TLSv1.2 TLS-ECDHE-RSA-WITH-AES-128-GCM-SHA256', *relaxed, '-sigalgs', 'RSA+SHA256')
        self.negotiate(None, *relaxed, '-sigalgs', 'RSA+SHA1')


class InteractiveServer:
    """An `openssl s_server` that relays its standard input to the client.

    A line holding only "k" makes it send a TLS 1.3 KeyUpdate instead, and "K"
    a KeyUpdate that also asks the client for one. Its output goes to a
    pseudo-terminal, not a pipe: the server acknowledges those commands through
    C stdio, which would hold the line back in a pipe until the server exits.
    """

    def __init__(self, folder, *options):
        probe = socket.socket()
        probe.bind(('127.0.0.1', 0))
        self.port = probe.getsockname()[1]
        probe.close()
        self.master, terminal = pty.openpty()
        self.process = subprocess.Popen(
            ['openssl', 's_server', '-accept', '127.0.0.1:%d' % self.port,
             '-cert', 'good.pem', '-key', 'good.key', *options],
            cwd=folder, stdin=subprocess.PIPE, stdout=terminal, stderr=terminal)
        os.close(terminal)
        self.output = b''
        self.position = 0
        self.ended = False
        self.changed = threading.Condition()
        self.watchdog = threading.Timer(90, self.process.kill)
        self.watchdog.start()
        # Read continuously, or a talkative server blocks on a full terminal.
        self.reader = threading.Thread(target=self.drain, daemon=True)
        self.reader.start()

    def drain(self):
        while True:
            try:
                chunk = os.read(self.master, 4096)
            except OSError:  # Linux reports the closed terminal as an error.
                chunk = b''
            with self.changed:
                self.output += chunk
                self.ended = not chunk
                self.changed.notify_all()
            if not chunk:
                return

    def wait_for(self, text, timeout=20):
        """Block until the server prints `text` after anything matched before."""
        with self.changed:
            self.changed.wait_for(lambda: self.output.find(text, self.position) >= 0 or self.ended, timeout)
            found = self.output.find(text, self.position)
            if found < 0:
                raise AssertionError('OpenSSL test server did not print %r:\n%s' %
                                     (text, self.output[-3000:].decode(errors='replace')))
            self.position = found + len(text)

    def send(self, data):
        self.process.stdin.write(data)
        self.process.stdin.flush()

    def update_keys(self, request):
        self.send(b'K\n' if request else b'k\n')
        self.wait_for(b'SSL_do_handshake -> 1')

    def __enter__(self):
        self.wait_for(b'ACCEPT')
        return self

    def __exit__(self, *error):
        self.watchdog.cancel()
        try:
            self.process.stdin.close()  # End of input makes the server leave.
        except OSError:
            pass
        try:
            self.process.wait(5)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
        self.reader.join(5)
        os.close(self.master)


class HttpsKeyUpdateTests(unittest.TestCase):
    """A TLS 1.3 server may change its keys at any time after the handshake."""

    HEAD = b'HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\n'
    SCRIPTED = ['update_not_requested', 'update_requested', 'updates_in_a_row', 'old_keys_refused',
                'bad_request_value', 'message_too_long', 'message_empty', 'not_at_record_end',
                'split_across_records', 'reply_through_stalled_transport', 'request_during_stalled_write']

    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.folder = Path(cls.temp.name)
        make_certificates(cls.folder)

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def download(self, suite, steps):
        """Serve "hello" to the production client with key updates on the way.

        Each step is response bytes to relay, or True/False for a KeyUpdate
        that does/does not ask the client to update too. Bytes must carry part
        of the body: the client reports the body bytes it holds, and the next
        step waits for that, so each step reaches the server on its own.
        """
        with InteractiveServer(self.folder, '-naccept', '1', '-tls1_3', '-ciphersuites', suite) as server:
            client = subprocess.Popen(
                [str(HARNESS), str(server.port), str(self.folder / 'ca.pem'), str(int(time.time())), 'progress'],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            watchdog = threading.Timer(40, client.kill)
            watchdog.start()
            report = []
            try:
                server.wait_for(b'Connection: close')
                body = 0
                for step in steps:
                    if isinstance(step, bool):
                        server.update_keys(request=step)
                        continue
                    server.send(step)
                    body += len(step.split(b'\r\n\r\n', 1)[-1])
                    for line in client.stdout:
                        report.append(line)
                        if line.strip() == 'received %d' % body:
                            break
                    else:
                        self.fail('The client stopped at: ' + ''.join(report))
                report.append(client.stdout.read())
                self.assertEqual(client.wait(20), 0, ''.join(report))
                self.assertIn('PASS', report[-1])
            finally:
                watchdog.cancel()
                if client.poll() is None:
                    client.kill()
                    client.wait()
                client.stdout.close()

    def test_key_update_during_download(self):
        for suite in TLS13_SUITES:
            for request in (False, True):
                with self.subTest(suite=suite, request=request):
                    self.download(suite, [self.HEAD + b'he', request, b'llo'])

    def test_key_updates_in_a_row(self):
        # Before any response data, then three more between two parts of the
        # body: the client ends four generations past its first keys.
        for suite in TLS13_SUITES:
            with self.subTest(suite=suite):
                self.download(suite, [True, self.HEAD + b'he', False, True, False, b'llo'])

    def test_scripted_key_updates(self):
        # See tests/host/tls_key_update.c for each scenario. The server only
        # completes the handshakes, one per scenario, and sends no tickets, so
        # that the program knows the number of the next record.
        for suite in TLS13_SUITES:
            with self.subTest(suite=suite):
                with InteractiveServer(self.folder, '-naccept', str(len(self.SCRIPTED)), '-tls1_3',
                                       '-ciphersuites', suite, '-num_tickets', '0') as server:
                    result = subprocess.run(
                        [str(KEY_UPDATE), str(server.port), str(self.folder / 'ca.pem'),
                         str(int(time.time())), 'scripted'],
                        timeout=80, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
                    self.assertEqual(result.returncode, 0, result.stdout)
                    self.assertEqual(result.stdout.split('\n')[:-1], ['PASS ' + name for name in self.SCRIPTED])

    def test_exchange_updates_both_directions(self):
        # The server asks the client to update before answering it. It must
        # then read a KeyUpdate from the client, and after it a second line
        # that only verifies under the client's next keys.
        for suite in TLS13_SUITES:
            with self.subTest(suite=suite):
                with InteractiveServer(self.folder, '-naccept', '1', '-tls1_3',
                                       '-ciphersuites', suite, '-msg') as server:
                    client = subprocess.Popen(
                        [str(KEY_UPDATE), str(server.port), str(self.folder / 'ca.pem'),
                         str(int(time.time())), 'exchange'],
                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
                    watchdog = threading.Timer(40, client.kill)
                    watchdog.start()
                    try:
                        server.wait_for(b'ping-1')
                        server.update_keys(request=True)
                        server.send(b'pong\n')
                        server.wait_for(b'<<< TLS 1.3, Handshake [length 0005], KeyUpdate')
                        server.wait_for(b'ping-2')
                        server.process.stdin.close()
                        output = client.communicate(timeout=20)[0]
                        self.assertEqual(client.returncode, 0, output)
                        self.assertIn('PASS exchange', output)
                    finally:
                        watchdog.cancel()
                        if client.poll() is None:
                            client.kill()
                            client.wait()
                        client.stdout.close()


def read_record(connection):
    """Read exactly one TLS record, header included."""
    def exactly(count):
        data = b''
        while len(data) < count:
            chunk = connection.recv(count - len(data))
            if not chunk:
                raise ConnectionError('Peer closed inside a TLS record')
            data += chunk
        return data

    header = exactly(5)
    return header + exactly(struct.unpack('>H', header[3:])[0])


def client_hello_layout(record):
    """Locate the cipher-suite list and each extension body of a ClientHello."""
    assert record[0] == 22 and record[5] == 1, 'Not a ClientHello'
    at = 5 + 4 + 2 + 32
    at += 1 + record[at]
    suites = (at + 2, at + 2 + struct.unpack('>H', record[at:at + 2])[0])
    at = suites[1]
    at += 1 + record[at]
    end = at + 2 + struct.unpack('>H', record[at:at + 2])[0]
    at += 2
    extensions = {}
    while at < end:
        kind, size = struct.unpack('>HH', record[at:at + 4])
        extensions[kind] = (at + 4, at + 4 + size)
        at += 4 + size
    assert at == end == len(record), 'ClientHello does not fill its record'
    return suites, extensions


def offer_tls12_at_most(record):
    """Rewrite a ClientHello's supported_versions so that TLS 1.3 is gone."""
    start, end = client_hello_layout(record)[1][43]
    changed = bytearray(record)
    for at in range(start + 1, end, 2):
        if changed[at:at + 2] == b'\x03\x04':
            changed[at:at + 2] = b'\x03\x03'
    assert changed != record
    return bytes(changed)


def offer_only_aes128(record):
    """Rewrite every TLS 1.3 cipher suite a ClientHello offers to AES-128-GCM."""
    start, end = client_hello_layout(record)[0]
    changed = bytearray(record)
    for at in range(start, end, 2):
        if changed[at:at + 2] in (b'\x13\x02', b'\x13\x03'):
            changed[at:at + 2] = b'\x13\x01'
    assert changed != record
    return bytes(changed)


def server_hello_fields(record):
    """Return (version, random, cipher suite, extension bodies) of a ServerHello."""
    assert record[0] == 22 and record[5] == 2, 'Not a ServerHello'
    version = struct.unpack('>H', record[9:11])[0]
    random = record[11:43]
    at = 44 + record[43]
    suite = struct.unpack('>H', record[at:at + 2])[0]
    at += 3
    extensions = {}
    if at < len(record):
        end = at + 2 + struct.unpack('>H', record[at:at + 2])[0]
        at += 2
        while at < end:
            kind, size = struct.unpack('>HH', record[at:at + 4])
            extensions[kind] = record[at + 4:at + 4 + size]
            at += 4 + size
    return version, random, suite, extensions


def only_alert(data):
    """Return the description if `data` is one unprotected fatal alert and nothing else.

    The record's own version field follows what the server claimed, so it is
    not compared.
    """
    if len(data) == 7 and data[0] == 21 and data[3:6] == b'\x00\x02\x02':
        return data[6]
    return None


ILLEGAL_PARAMETER = 47
PROTOCOL_VERSION = 70
# RFC 8446 section 4.1.3: a server that could have used TLS 1.3 ends its
# random with one of these when it negotiates TLS 1.2, or anything older.
DOWNGRADE_TO_TLS12 = b'DOWNGRD\x01'
DOWNGRADE_BELOW_TLS12 = b'DOWNGRD\x00'


class TamperingProxy:
    """An attacker on the path between the client and a real TLS server.

    It may rewrite the client's first record, its ClientHello. Everything else
    passes through untouched. It keeps the server's first record and whatever
    the client sent after its hello, for the test to inspect.
    """

    def __init__(self, server_port, tamper=None):
        self.server_port = server_port
        self.tamper = tamper
        self.listener = socket.socket()
        self.listener.bind(('127.0.0.1', 0))
        self.listener.listen(1)
        self.listener.settimeout(20)
        self.port = self.listener.getsockname()[1]
        self.from_server = b''
        self.client_reply = b''
        self.errors = []
        self.thread = threading.Thread(target=self.relay, daemon=True)
        self.thread.start()

    def relay(self):
        try:
            client, _ = self.listener.accept()
            server = socket.create_connection(('127.0.0.1', self.server_port), timeout=20)
            with client, server:
                hello = read_record(client)
                server.sendall(self.tamper(hello) if self.tamper else hello)
                while True:
                    ready = select.select([client, server], [], [], 20)[0]
                    if not ready:
                        raise TimeoutError('Proxied connection went quiet')
                    for source in ready:
                        try:
                            data = source.recv(65536)
                        except ConnectionError:
                            data = b''
                        if not data:
                            return
                        if source is client:
                            self.client_reply += data
                            server.sendall(data)
                        else:
                            self.from_server += data
                            client.sendall(data)
        except (BrokenPipeError, ConnectionResetError):
            pass  # One side gave up, which is what a refused attack looks like.
        except BaseException as error:
            self.errors.append(error)
        finally:
            self.listener.close()

    def server_hello(self):
        size = 5 + struct.unpack('>H', self.from_server[3:5])[0]
        return server_hello_fields(self.from_server[:size])


class HttpsDowngradeTests(unittest.TestCase):
    """Attempts to make the client settle for less than it and the server support."""

    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.folder = Path(cls.temp.name)
        make_certificates(cls.folder)

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def run_client(self, port, expected):
        subprocess.run([str(HARNESS), str(port), str(self.folder / 'ca.pem'), str(int(time.time())),
                        'success' if expected else 'failure'], check=True, timeout=20)

    def through_proxy(self, tamper, minimum, maximum, expected):
        """Download through a proxy from a real server; return (proxy, versions served)."""
        listener = socket.socket()
        listener.bind(('127.0.0.1', 0))
        listener.listen(1)
        listener.settimeout(20)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.minimum_version = minimum
        context.maximum_version = maximum
        context.load_cert_chain(self.folder / 'good.pem', self.folder / 'good.key')
        served = []
        errors = []

        def serve():
            try:
                connection, _ = listener.accept()
                connection.settimeout(10)
                try:
                    with context.wrap_socket(connection, server_side=True) as stream:
                        served.append(stream.version())
                        request = b''
                        while b'\r\n\r\n' not in request:
                            chunk = stream.recv(4096)
                            if not chunk:
                                return
                            request += chunk
                        stream.sendall(b'HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello')
                except (ssl.SSLError, OSError):
                    if expected:
                        raise
                finally:
                    connection.close()
            except BaseException as error:
                errors.append(error)
            finally:
                listener.close()

        thread = threading.Thread(target=serve, daemon=True)
        thread.start()
        proxy = TamperingProxy(listener.getsockname()[1], tamper)
        self.run_client(proxy.port, expected)
        thread.join(22)
        proxy.thread.join(22)
        self.assertFalse(thread.is_alive() or proxy.thread.is_alive())
        self.assertFalse(errors + proxy.errors, errors + proxy.errors)
        return proxy, served

    def test_proxy_alone_changes_nothing(self):
        # The control for every case below: relaying alone breaks nothing.
        for version, name in [(ssl.TLSVersion.TLSv1_3, 'TLSv1.3'), (ssl.TLSVersion.TLSv1_2, 'TLSv1.2')]:
            with self.subTest(version=name):
                served = self.through_proxy(None, ssl.TLSVersion.TLSv1_2, version, True)[1]
                self.assertEqual(served, [name])

    def test_stripped_tls13_is_refused_at_the_server_hello(self):
        # The attacker hides the client's TLS 1.3 offer from a server that
        # supports it. The server falls back to TLS 1.2 and says so in its
        # random; the client must stop there, before any key exchange.
        proxy, served = self.through_proxy(offer_tls12_at_most, ssl.TLSVersion.TLSv1_2,
                                           ssl.TLSVersion.TLSv1_3, False)
        version, random, _, _ = proxy.server_hello()
        self.assertEqual(version, 0x0303)
        self.assertEqual(random[-8:], DOWNGRADE_TO_TLS12)
        self.assertEqual(only_alert(proxy.client_reply), ILLEGAL_PARAMETER)
        self.assertEqual(served, [])

    def test_changed_hello_fails_without_the_marker(self):
        # The same rewrite against a server that has no TLS 1.3 to give up, so
        # nothing marks its hello. The client carries on, and the handshake
        # still cannot finish: both ends must have seen the same hello.
        proxy, served = self.through_proxy(offer_tls12_at_most, ssl.TLSVersion.TLSv1_2,
                                           ssl.TLSVersion.TLSv1_2, False)
        version, random, _, _ = proxy.server_hello()
        self.assertEqual(version, 0x0303)
        self.assertNotIn(random[-8:], (DOWNGRADE_TO_TLS12, DOWNGRADE_BELOW_TLS12))
        self.assertEqual(proxy.client_reply[:1], b'\x16')  # Its key exchange went out.
        self.assertEqual(served, [])

    def test_weakened_cipher_list_is_refused(self):
        # The attacker leaves the client's TLS 1.3 offer with one cipher. The
        # server picks it; the keys derive from the hello each side saw, so
        # the client cannot read the rest of the handshake.
        proxy, served = self.through_proxy(offer_only_aes128, ssl.TLSVersion.TLSv1_3,
                                           ssl.TLSVersion.TLSv1_3, False)
        _, _, suite, extensions = proxy.server_hello()
        self.assertEqual(extensions[43], b'\x03\x04')
        self.assertEqual(suite, 0x1301)
        self.assertEqual(served, [])

    def answer_hello_with(self, version, marker):
        """Answer the client's hello with a bare ServerHello; return its reply."""
        listener = socket.socket()
        listener.bind(('127.0.0.1', 0))
        listener.listen(1)
        listener.settimeout(20)
        reply = []
        errors = []

        def serve():
            try:
                connection, _ = listener.accept()
                connection.settimeout(3)
                with connection:
                    read_record(connection)
                    random = os.urandom(24) + (marker or os.urandom(8))
                    # ECDHE-RSA with AES-128-GCM, which the client offers; no
                    # session, compression or extensions.
                    body = struct.pack('>H', version) + random + b'\x00\xc0\x2f\x00'
                    message = b'\x02' + struct.pack('>I', len(body))[1:] + body
                    connection.sendall(b'\x16\x03\x03' + struct.pack('>H', len(message)) + message)
                    data = b''
                    try:
                        while True:
                            chunk = connection.recv(4096)
                            if not chunk:
                                break
                            data += chunk
                    except (socket.timeout, ConnectionError):
                        pass  # A client that says nothing is waiting for more.
                    reply.append(data)
            except BaseException as error:
                errors.append(error)
            finally:
                listener.close()

        thread = threading.Thread(target=serve, daemon=True)
        thread.start()
        self.run_client(listener.getsockname()[1], False)
        thread.join(22)
        self.assertFalse(thread.is_alive())
        self.assertFalse(errors, errors)
        return reply[0]

    def test_downgrade_marker_alone_is_refused(self):
        # Three TLS 1.2 hellos that differ only in the last eight bytes of the
        # random. Without a marker the client waits for the certificate.
        self.assertEqual(self.answer_hello_with(0x0303, None), b'')
        for marker in (DOWNGRADE_TO_TLS12, DOWNGRADE_BELOW_TLS12):
            with self.subTest(marker=marker):
                self.assertEqual(only_alert(self.answer_hello_with(0x0303, marker)), ILLEGAL_PARAMETER)

    def test_protocols_before_tls12_are_refused(self):
        for version, name in [(0x0302, 'TLS 1.1'), (0x0301, 'TLS 1.0'), (0x0300, 'SSL 3.0')]:
            with self.subTest(version=name):
                self.assertEqual(only_alert(self.answer_hello_with(version, None)), PROTOCOL_VERSION)


if __name__ == '__main__':
    unittest.main()
