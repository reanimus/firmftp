#!/usr/bin/env python3
"""Optional macOS tcpdump capture for the operator's FTP client run."""
import pwd
import ipaddress
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]


def destination(path):
    """Fresh, owner-only directory below the project's ignored local directory."""
    path = Path(os.path.abspath(path))
    local = ROOT / 'local'
    if not path.is_relative_to(local) or path == local:
        raise ValueError('Capture directory must be new and under local/')
    if any(p.is_symlink() for p in (path, *path.parents)):
        raise ValueError('Capture path contains a symlink')
    if not path.parent.is_dir():
        raise ValueError('Capture parent must exist')
    path.mkdir(mode=0o700)  # No overwrite/reuse, including an existing empty folder.
    return path


def interface_for(host):
    if sys.platform != 'darwin':
        raise ValueError('Automatic capture interface selection requires macOS')
    try:
        result = subprocess.run(['/sbin/route', '-n', 'get', str(ipaddress.IPv4Address(host))],
                                capture_output=True, text=True, check=True, timeout=5)
    except subprocess.SubprocessError as error:
        raise OSError('Could not select capture interface') from error
    match = re.search(r'^\s*interface:\s*(\S+)\s*$', result.stdout, re.M)
    if not match:
        raise ValueError('No route interface')
    return match.group(1)


class Capture:
    def __init__(self, host, path, interface=None):
        self.host = str(ipaddress.IPv4Address(host))
        self.requested_path = path
        self.interface = interface
        self.process = None
        self.log = None

    def __enter__(self):
        if sys.platform != 'darwin':
            raise ValueError('This optional capture helper currently supports macOS')
        if os.geteuid() == 0:
            raise ValueError('Run the client as your normal user, not through sudo')
        interface = self.interface or interface_for(self.host)
        if not re.fullmatch(r'[A-Za-z][A-Za-z0-9_.:-]{0,63}', interface):
            raise ValueError('Invalid interface')
        self.path = destination(self.requested_path)
        print('Packet capture is private: it includes FTP passwords and file contents.\n'
              'sudo may request your Mac password to open the capture interface.', flush=True)
        # Only tcpdump is privileged; the FTP client stays under the operator UID.
        # -Z drops capture privileges after opening the interface. Two rotating
        # 64 MB files bound disk use (plus at most one captured packet per file).
        try:
            subprocess.run(['/usr/bin/sudo', '-v'], check=True)
        except subprocess.SubprocessError as error:
            raise OSError('Capture privilege setup failed') from error
        self.log = (self.path / 'tcpdump.log').open('xb')
        os.chmod(self.log.name, 0o600)
        command = ['/usr/bin/sudo', '-n', '/usr/sbin/tcpdump', '-i', interface,
                   '-nn', '--immediate-mode', '-U', '-s', '0', '-C', '64', '-W', '2',
                   '-Z', pwd.getpwuid(os.getuid()).pw_name, '-w', str(self.path / 'trace.pcap'),
                   'host ' + self.host + ' and tcp']
        try:
            self.process = subprocess.Popen(command, stdin=subprocess.DEVNULL,
                                            stdout=subprocess.DEVNULL, stderr=self.log,
                                            env={**os.environ, 'LC_ALL': 'C'}, umask=0o077)
            end = time.monotonic() + 10
            while time.monotonic() < end:
                if self.process.poll() is not None:
                    raise OSError('tcpdump failed to start; inspect private tcpdump.log')
                # Do not begin login before tcpdump confirms its interface is open.
                if b'listening on ' in (self.path / 'tcpdump.log').read_bytes():
                    print('Packet capture ready.', flush=True)
                    return self
                time.sleep(0.05)
            raise OSError('tcpdump startup deadline; inspect private tcpdump.log')
        except BaseException:
            self.close()
            raise

    def close(self):
        try:
            if self.process is not None:
                # sudo forwards user-generated INT/TERM to its child (macOS sudo
                # manual, Signal handling). Never SIGKILL just the sudo monitor.
                for sig in (signal.SIGINT, signal.SIGTERM):
                    if self.process.poll() is not None:
                        break
                    try:
                        self.process.send_signal(sig)
                    except ProcessLookupError:
                        break
                    try:
                        self.process.wait(timeout=5)
                        break
                    except subprocess.TimeoutExpired:
                        pass
                if self.process.poll() is None:
                    raise OSError('tcpdump did not stop; stop capture from another terminal')
        finally:
            if self.log is not None:
                self.log.close()

    def __exit__(self, exc_type, exc, tb):
        ended_early = self.process.poll() is not None
        try:
            # Let the last ACK/FIN reach tcpdump before interrupting its reader.
            # -U flushes output only; --immediate-mode also disables BPF batching.
            if not ended_early:
                time.sleep(0.25)
        finally:
            self.close()
        if ended_early or self.process.returncode != 0:
            raise OSError('Packet capture ended unexpectedly; inspect private tcpdump.log')
