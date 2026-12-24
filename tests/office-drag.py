#!/usr/bin/python3
"""Drag two files out of a Windows program (COMMAND) into a Wayland and an X11 program, on a hidden KDE desktop.

office-drag.py COMMAND...   Needs kwin_wayland and GTK 4 for Python. The mouse is simulated there only."""
import os
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path


# Beside the source, which opens at the top left corner. KWin forces both.
RULE = """[General]
count=1
rules=1
[1]
wmclass=ms365-target
wmclassmatch=2
position=400,0
positionrule=2
size=800,700
sizerule=2
"""


class Mouse:
    """A client of KWin's org_kde_kwin_fake_input protocol."""

    def __init__(self):
        self.s = socket.socket(socket.AF_UNIX)
        self.s.connect(os.path.join(os.environ['XDG_RUNTIME_DIR'], os.environ['WAYLAND_DISPLAY']))
        self.send(1, 1, struct.pack('I', 2))   # get_registry
        self.send(1, 0, struct.pack('I', 3))   # sync
        data = b''
        while True:
            data += self.s.recv(65536)
            at = 0
            while len(data) >= at + 8 and len(data) >= at + (struct.unpack_from('I', data, at + 4)[0] >> 16):
                sender, head = struct.unpack_from('II', data, at)
                body = data[at + 8:at + (head >> 16)]
                at += head >> 16
                if sender == 2 and body[8:].startswith(b'org_kde_kwin_fake_input\0'):
                    name = body[:4]
                if sender == 3:
                    self.send(2, 0, name + self.text('org_kde_kwin_fake_input') + struct.pack('II', 4, 4))
                    self.send(4, 0, self.text('test') + self.text('test'))
                    return
            data = data[at:]

    @staticmethod
    def text(value):
        raw = value.encode() + b'\0'
        return struct.pack('I', len(raw)) + raw + bytes(-len(raw) % 4)

    def send(self, target, opcode, body):
        self.s.sendall(struct.pack('II', target, (len(body) + 8) << 16 | opcode) + body)

    def move(self, x, y):
        self.send(4, 9, struct.pack('ii', x * 256, y * 256))

    def button(self, down):
        self.send(4, 2, struct.pack('II', 0x110, down))


def receive():
    """Show a window for the drop and print the contents of the dropped files."""
    import gi
    gi.require_version('Gtk', '4.0')
    gi.require_version('Gdk', '4.0')
    from gi.repository import Gdk, GLib, Gtk

    def drop(_target, value, _x, _y):
        for f in value.get_files():
            path = Path(f.get_path())
            print(f'got {path.name}={path.read_text()}', flush=True)
        return True

    GLib.set_prgname('ms365-target')   # The window's class
    Gtk.init()
    window = Gtk.Window(title='target')
    target = Gtk.DropTarget.new(Gdk.FileList, Gdk.DragAction.COPY)
    target.connect('drop', drop)
    window.add_controller(target)
    window.present()
    print('ready', flush=True)
    GLib.timeout_add_seconds(45, sys.exit)
    GLib.MainLoop().run()


def inside(out, command):
    """Runs on the hidden desktop."""
    me = [sys.executable, __file__]
    logs = {}

    def start(name, args, **env):
        logs[name] = Path(out, name)
        with open(logs[name], 'w') as f:
            return subprocess.Popen(args, stdout=f, stdin=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env={**os.environ, **env})

    def wait(name, text, count=1):
        for _ in range(300):
            if logs[name].read_text(errors='replace').count(text) >= count:
                return
            time.sleep(.1)
        raise AssertionError(f'{name} did not say {text!r}: {logs[name].read_text(errors="replace")!r}')

    def drag(*places):
        for place in (100, 125, 150):
            mouse.move(place, place)
            time.sleep(.2)
        mouse.button(1)
        time.sleep(.5)
        for x, y in places:
            for step in range(1, 21):
                mouse.move(150 + (x - 150) * step // 20, 150 + (y - 150) * step // 20)
                time.sleep(.02)
            time.sleep(1)
        mouse.button(0)

    expected = {'got März 100%.txt=first file', 'got .._.._outside.txt=second file'}
    mouse = Mouse()
    for backend in ('wayland', 'x11'):
        target = start(backend, [*me, '--receive'], GDK_BACKEND=backend)
        wait(backend, 'ready')
        time.sleep(1)
        logs['source'] = Path(out, 'source-' + backend)
        logs['source'].touch()
        source = start('wine', [*command, 'Z:' + str(logs['source']).replace('/', '\\')])
        wait('source', 'ready')
        time.sleep(1)
        drag((900, 600), (150, 150))   # Back to where it started: no drop
        wait('source', 'drag')
        time.sleep(1)
        assert 'got' not in logs[backend].read_text(), 'a cancelled drag was dropped'
        drag((900, 600))
        wait('source', 'drag', 2)
        wait(backend, 'got', 2)
        assert set(logs[backend].read_text().splitlines()[1:]) == expected, logs[backend].read_text()
        for process in target, source:
            process.kill()
            process.wait()
    Path(out, 'passed').touch()


def main():
    if sys.argv[1] == '--receive':
        receive()
    elif sys.argv[1] == '--inside':
        inside(sys.argv[2], sys.argv[3:])
    else:
        import shlex
        with tempfile.TemporaryDirectory() as out:
            Path(out, 'kwinrulesrc').write_text(RULE)
            env = {k: v for k, v in os.environ.items() if k not in ('DISPLAY', 'WAYLAND_DISPLAY')}
            env.update(XDG_CONFIG_HOME=out, KWIN_WAYLAND_NO_PERMISSION_CHECKS='1')
            inner = shlex.join([sys.executable, __file__, '--inside', out, *sys.argv[1:]])
            log = subprocess.run(['timeout', '90', 'kwin_wayland', '--virtual', '--width', '1280', '--height', '800', '--xwayland',
                                  '--socket', f'ms365-drag-{os.getpid()}', '--no-lockscreen', '--no-global-shortcuts',
                                  '--exit-with-session', inner], env=env, capture_output=True, text=True).stderr
            if not Path(out, 'passed').exists():
                sys.exit(log[-2000:] + '\nDragging files out failed.')
        print('Drag test passed: files reached a Wayland and an X11 program.')


if __name__ == '__main__':
    main()
