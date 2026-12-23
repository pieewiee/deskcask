#!/usr/bin/python3 -I
"""Open Outlook PDF attachments in native Microsoft Edge and Teams links in the Linux Teams app."""
import os
import re
import stat
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EDGE = '/usr/bin/microsoft-edge-stable'
SOCKET = ROOT / 'data/.outlook-pdf.sock'
CACHE = ROOT / 'data/prefix/drive_c/users/steamuser/AppData/Local/Microsoft/Windows/INetCache/Content.Outlook'


def local_pdf(uri):
    """Decode the path for matching, keeping the original URI for transport."""
    if uri[:5].lower() != 'file:':
        return None
    from urllib.parse import urlsplit, unquote
    try:
        parts = urlsplit(uri)
        if parts.scheme != 'file' or parts.netloc or parts.query or parts.fragment:
            return None
        file = Path(unquote(parts.path, errors='strict'))
        if not file.is_absolute() or file.suffix.lower() != '.pdf' or '..' in file.parts or '\0' in str(file):
            return None
        return file
    except ValueError:
        return None


def attachment(uri, cache=CACHE):
    file = local_pdf(uri)
    if file is None:
        return None
    try:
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


# Outlook's own join button sends msteams:https://teams...
TEAMS = re.compile(r"(?:(?:https|msteams|msteams:https)://(teams\.(?:microsoft\.com|cloud\.microsoft|live\.com))|msteams:)"
                   r"(/(?:(?:v2|lm)/)?(?:l/(?:meetup-join|meetnow-join|call|chat)|meet)/[^/].*)", re.I)


def teams_link(uri):
    """Return a join, call or chat link in the form for the Teams app. Other links stay with the browser."""
    from urllib.parse import quote
    if len(uri) > 8192:
        return None
    match = TEAMS.fullmatch(quote(uri, safe="%:/?#[]@!$&'()*+,;=~", errors='replace'))
    return match and f'msteams://{(match[1] or "teams.microsoft.com").lower()}{match[2]}'


def forward(uri):
    file = local_pdf(uri)
    if teams_link(uri) or file is not None and file.parent.parent.name == CACHE.name:
        import socket
        try:
            with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as client:
                client.settimeout(3)
                client.connect(str(SOCKET))
                client.sendall(os.fsencode(uri))
                # After sending, a slow copy must not trigger a second browser.
                try:
                    if client.recv(1) != b'0':
                        return
                except OSError:
                    return
        except OSError:
            pass
    os.execlp('xdg-open', 'xdg-open', uri)


# Outlook removes the original when the message window closes. Recheck the
# open file and copy its bytes before acknowledging the request.
LIFETIME = 3600


def runtime_folder():
    base = Path(os.environ.get('XDG_RUNTIME_DIR') or f'/run/user/{os.getuid()}')
    if not base.is_absolute():
        raise OSError('Private runtime directory unavailable')
    root = base / 'ms365-outlook-pdf'
    for folder in (base, root):
        if folder == root:
            folder.mkdir(mode=0o700, exist_ok=True)
        info = folder.lstat()
        if not stat.S_ISDIR(info.st_mode) or info.st_uid != os.getuid() or info.st_mode & 0o077:
            raise OSError('Runtime directory is not private')
    return root


def expire(root, now):
    for folder in root.glob('view-*'):
        try:
            if folder.is_symlink() or not folder.is_dir() or now - folder.stat().st_mtime < LIFETIME:
                continue
            for file in folder.iterdir():
                if file.suffix.lower() == '.pdf' and file.is_file() and not file.is_symlink():
                    file.unlink()
            folder.rmdir()
        except OSError:
            continue


def snapshot(path, root):
    import shutil
    import tempfile
    fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_NOFOLLOW)
    with os.fdopen(fd, 'rb') as src:
        info = os.fstat(fd)
        if info.st_uid != os.getuid() or not stat.S_ISREG(info.st_mode):
            raise OSError('Invalid attachment')
        header = src.read(1024)
        if b'%PDF-' not in header:
            raise OSError('Invalid PDF')
        folder = Path(tempfile.mkdtemp(prefix='view-', dir=root))
        target = folder / path.name
        try:
            with target.open('xb') as dest:
                dest.write(header)
                shutil.copyfileobj(src, dest)
            if target.stat().st_size != info.st_size:
                raise OSError('Incomplete attachment')
            target.chmod(0o400)
            return target
        except OSError:
            target.unlink(missing_ok=True)
            folder.rmdir()
            raise


def report_error(message):
    # A failed launch should be visible without including attachment names or links.
    import subprocess
    try:
        subprocess.run(['/usr/bin/notify-send', 'Outlook', message], timeout=5, stdin=subprocess.DEVNULL,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except (OSError, subprocess.TimeoutExpired):
        pass


def start(command, message):
    import subprocess
    import threading
    process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL)
    threading.Thread(target=lambda: process.wait() and report_error(message), daemon=True).start()


def launch_teams(link):
    """Use the desktop's default app. The portal in the Steam runtime keeps asking which app to use."""
    import subprocess
    try:
        handler = subprocess.run(['/usr/bin/xdg-mime', 'query', 'default', 'x-scheme-handler/msteams'],
                                 timeout=2, stdin=subprocess.DEVNULL, capture_output=True).stdout.strip()
        if not handler:
            return b'0'
        start(['/usr/bin/xdg-open', link], 'The Teams app could not open the link.')
    except (OSError, subprocess.TimeoutExpired):
        return b'0'
    return b'1'


def launch_pdf(path):
    import threading
    message = 'Microsoft Edge could not open the PDF attachment.'
    copy = None
    try:
        copy = snapshot(path, runtime_folder())
        # Encode spaces, non-ASCII characters, '#' and '%' exactly once.
        start([EDGE, '--new-window', copy.as_uri()], message)
    except OSError:
        if copy is not None:
            copy.unlink(missing_ok=True)
            copy.parent.rmdir()
        threading.Thread(target=report_error, args=(message,), daemon=True).start()
        return b'E'
    return b'1'


def serve(pid):
    import fcntl
    import select
    import socket
    import struct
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
            cleanup = 0
            while True:
                if time.monotonic() >= cleanup:
                    try:
                        expire(runtime_folder(), time.time())
                    except OSError:
                        pass
                    cleanup = time.monotonic() + 60
                ready = select.select([server, pidfd], [], [], 60)[0]
                if pidfd in ready:
                    break
                if server not in ready:
                    continue
                conn, _ = server.accept()
                with conn:
                    conn.settimeout(2)
                    try:
                        _, uid, _ = struct.unpack('3i', conn.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
                        if uid != os.getuid():
                            continue
                        data, _, flags, _ = conn.recvmsg(16384)
                        uri = '' if flags & socket.MSG_TRUNC else os.fsdecode(data)
                        if link := teams_link(uri):
                            conn.sendall(launch_teams(link))
                            continue
                        path = attachment(uri)
                        conn.sendall(launch_pdf(path) if path is not None else b'0')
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
