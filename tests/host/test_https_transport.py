"""Real TLS validation over a loopback shim for the production raw client."""
import os
from pathlib import Path
import socket
import ssl
import subprocess
import tempfile
import threading
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]


class HttpsTransportTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.folder = Path(cls.temp.name)

        def openssl(*args):
            subprocess.run(['openssl', *args], cwd=cls.folder, check=True,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

        openssl('req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-sha256', '-days', '1',
                '-subj', '/CN=firmftp ephemeral test CA', '-keyout', 'ca.key', '-out', 'ca.pem')
        for name, hostname in [('good', 'github.com'), ('wrong', 'wrong.invalid')]:
            openssl('req', '-newkey', 'rsa:2048', '-nodes', '-sha256', '-subj', '/CN=' + hostname,
                    '-keyout', name + '.key', '-out', name + '.csr')
            (cls.folder / (name + '.ext')).write_text(
                'basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\n'
                'extendedKeyUsage=serverAuth\nsubjectAltName=DNS:' + hostname +
                ',DNS:release-assets.githubusercontent.com\n')
            openssl('x509', '-req', '-in', name + '.csr', '-CA', 'ca.pem', '-CAkey', 'ca.key',
                    '-CAcreateserial', '-days', '1', '-sha256', '-extfile', name + '.ext', '-out', name + '.pem')

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def exchange(self, expected=True, name='good', offset=0, response=None, redirect=None, trust=None, large=False):
        server = socket.socket()
        server.bind(('127.0.0.1', 0))
        server.listen(2)
        server.settimeout(20)
        port = server.getsockname()[1]
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.minimum_version = ssl.TLSVersion.TLSv1_2
        context.maximum_version = ssl.TLSVersion.TLSv1_2
        context.load_cert_chain(self.folder / (name + '.pem'), self.folder / (name + '.key'))
        errors = []

        def serve():
            try:
                for request_index in range(2 if redirect and redirect.startswith('https:') and expected else 1):
                    connection, _ = server.accept()
                    connection.settimeout(10)
                    try:
                        with context.wrap_socket(connection, server_side=True) as stream:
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
        subprocess.run([str(ROOT / 'build/host/https-transport'), str(port),
                        str(trust or self.folder / 'ca.pem'), str(int(time.time()) + offset),
                        ('large' if large else 'success') if expected else 'failure'], check=True, timeout=20, env=env)
        thread.join(22)
        self.assertFalse(thread.is_alive())
        self.assertFalse(errors, errors)

    def test_verified_fragmented_tls(self):
        self.exchange()

    def test_verified_release_redirect(self):
        self.exchange(redirect='https://release-assets.githubusercontent.com/path?token=123')

    def test_chunked_body(self):
        self.exchange(response=b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nhe\r\n3\r\nllo\r\n0\r\n\r\n')

    def test_download_reuses_heap_scratch_after_redirect(self):
        body = bytes(index % 251 for index in range(8193))
        self.exchange(large=True,
                      redirect='https://release-assets.githubusercontent.com/payload',
                      response=b'HTTP/1.1 200 OK\r\nContent-Length: 8193\r\n\r\n' + body)

    def test_wrong_hostname(self):
        self.exchange(expected=False, name='wrong')

    def test_expired_certificate(self):
        self.exchange(expected=False, offset=3 * 86400)

    def test_future_certificate(self):
        self.exchange(expected=False, offset=-3 * 86400)

    def test_untrusted_certificate(self):
        self.exchange(expected=False, trust=ROOT / 'config/update-ca.pem')

    def test_truncated_download(self):
        self.exchange(expected=False, response=b'HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nhello')

    def test_http_downgrade(self):
        self.exchange(expected=False, redirect='http://github.com/payload')


if __name__ == '__main__':
    unittest.main()
