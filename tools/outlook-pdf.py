#!/usr/bin/python3 -I
"""Pass a selected Outlook PDF to the host's default viewer from the Steam runtime."""
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOCKET = ROOT / 'data/.outlook-pdf.sock'
CACHE = ROOT / 'data/prefix/drive_c/users/steamuser/AppData/Local/Microsoft/Windows/INetCache/Content.Outlook'


def attachment(uri, cache=CACHE):
    from urllib.parse import urlsplit, unquote
    import stat
    try:
        parts = urlsplit(uri)
        if parts.scheme != 'file' or parts.netloc or parts.query or parts.fragment:
            return None
        file = Path(unquote(parts.path, errors='strict'))
        if not file.is_absolute() or file.suffix.lower() != '.pdf' or '..' in file.parts:
            return None
        # Only regular files in an immediate subdirectory of this prefix's cache.
        if file.parent.parent.resolve(strict=True) != cache.resolve(strict=True):
            return None
        if file.parent.is_symlink() or file.is_symlink():
            return None
        info = file.stat()
        if info.st_uid != os.getuid() or not stat.S_ISREG(info.st_mode):
            return None
        with file.open('rb') as f:
            if b'%PDF-' not in f.read(1024):
                return None
        return file.resolve(strict=True)
    except (OSError, ValueError, RuntimeError):
        return None


def forward(uri):
    if uri.startswith('file:') and 'Content.Outlook/' in uri and uri.lower().endswith('.pdf'):
        import socket
        try:
            with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as client:
                client.settimeout(3)
                client.connect(str(SOCKET))
                client.sendall(os.fsencode(uri))
                if client.recv(1) == b'1':
                    return
        except OSError:
            pass
    os.execlp('xdg-open', 'xdg-open', uri)


def serve(pid):
    import fcntl
    import select
    import socket
    import struct
    import subprocess
    import threading
    proc = Path('/proc') / str(pid)
    pidfd = os.pidfd_open(int(pid))
    if (proc/'comm').read_text().strip().lower() != 'outlook.exe':
        return
    env = (proc/'environ').read_bytes().split(b'\0')
    prefix = next((Path(os.fsdecode(v[11:])) for v in env if v.startswith(b'WINEPREFIX=')), None)
    if not prefix or prefix.resolve() != (ROOT/'data/prefix').resolve():
        return
    os.umask(0o077)
    with SOCKET.with_suffix('.lock').open('a') as lock, socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as server:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            return
        if SOCKET.is_socket():
            SOCKET.unlink()
        server.bind(str(SOCKET))
        server.listen(4)
        try:
            while pidfd not in select.select([server, pidfd], [], [])[0]:
                conn, _ = server.accept()
                with conn:
                    conn.settimeout(2)
                    try:
                        _, uid, _ = struct.unpack('3i',conn.getsockopt(socket.SOL_SOCKET,socket.SO_PEERCRED,12))
                        if uid != os.getuid():
                            continue
                        data, _, flags, _ = conn.recvmsg(16384)
                        path = None if flags & socket.MSG_TRUNC else attachment(os.fsdecode(data))
                        if path is not None:
                            # Launch asynchronously. Never invoke a shell or keep a copy.
                            viewer = subprocess.Popen(['/usr/bin/xdg-open', str(path)], stdin=subprocess.DEVNULL,
                                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                            threading.Thread(target=viewer.wait, daemon=True).start()
                        conn.sendall(b'1' if path is not None else b'0')
                    except OSError:
                        continue
        finally:
            SOCKET.unlink(missing_ok=True)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == '--serve':
        serve(sys.argv[2])
    elif len(sys.argv) == 2:
        forward(sys.argv[1])
    else:
        sys.exit(2)
