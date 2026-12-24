#!/usr/bin/python3
"""Offer files that are dragged out of an Office window to other programs.

Office (tools/office-drag.c) starts this for one drag, with the drag's directory as a Windows path.
The file "out" tells Office that the pointer is over another program, "ready" says that the files are
written, "up" that the button was released there, and "end" that Office is done with the drag. This speaks XDND, which KWin passes on to Wayland programs."""
import os
import re
import shutil
import sys
import time
from ctypes import (CDLL, CFUNCTYPE, POINTER, Structure, Union, byref, c_char_p, c_int, c_long, c_uint,
                    c_ulong, c_void_p, cast)
from pathlib import Path

X = CDLL('libX11.so.6')
X.XOpenDisplay.restype = c_void_p
for name in ('XDefaultRootWindow', 'XCreateSimpleWindow', 'XInternAtom'):
    getattr(X, name).restype = c_ulong


class ClientMessage(Structure):
    _fields_ = [('type', c_int), ('serial', c_ulong), ('sent', c_int), ('display', c_void_p), ('window', c_ulong),
                ('message', c_ulong), ('format', c_int), ('data', c_long * 5)]


class SelectionRequest(Structure):
    _fields_ = [('type', c_int), ('serial', c_ulong), ('sent', c_int), ('display', c_void_p), ('owner', c_ulong),
                ('requestor', c_ulong), ('selection', c_ulong), ('target', c_ulong), ('property', c_ulong),
                ('time', c_ulong)]


class SelectionNotify(Structure):
    _fields_ = [('type', c_int), ('serial', c_ulong), ('sent', c_int), ('display', c_void_p), ('requestor', c_ulong),
                ('selection', c_ulong), ('target', c_ulong), ('property', c_ulong), ('time', c_ulong)]


class Event(Union):
    _fields_ = [('type', c_int), ('client', ClientMessage), ('request', SelectionRequest),
                ('notify', SelectionNotify), ('pad', c_long * 24)]


class ClassHint(Structure):
    _fields_ = [('name', c_void_p), ('cls', c_void_p)]


ATOM, CLIENT_MESSAGE, SELECTION_REQUEST, SELECTION_NOTIFY, BUTTON1 = 4, 33, 30, 31, 1 << 8


class Drag:
    def __init__(self, directory):
        self.dir = directory
        self.d = c_void_p(X.XOpenDisplay(None))
        if not self.d:
            sys.exit('no display')
        # Windows can vanish at any time. That must not end the drag.
        self.handler = CFUNCTYPE(c_int, c_void_p, c_void_p)(lambda *_: 0)
        X.XSetErrorHandler(self.handler)
        self.root = X.XDefaultRootWindow(self.d)
        self.window = X.XCreateSimpleWindow(self.d, c_ulong(self.root), -10, -10, 1, 1, 0, c_ulong(0), c_ulong(0))
        self.target = None
        self.accepted = self.finished = self.waiting = False
        self.place = None
        self.requests = []

    def atom(self, name):
        return X.XInternAtom(self.d, name.encode(), 0)

    def office(self, window):
        """Office windows get the drag from Wine."""
        hint = ClassHint()
        if not X.XGetClassHint(self.d, c_ulong(window), byref(hint)):
            return False
        cls = cast(hint.cls, c_char_p).value or b''
        X.XFree(c_void_p(hint.name))
        X.XFree(c_void_p(hint.cls))
        return cls.startswith(b'steam_app_36500000')

    def aware(self, window):
        kind, size, count, left, data = c_ulong(), c_int(), c_ulong(), c_ulong(), POINTER(c_ulong)()
        X.XGetWindowProperty(self.d, c_ulong(window), c_ulong(self.atom('XdndAware')), c_long(0), c_long(1), 0,
                             c_ulong(ATOM), byref(kind), byref(size), byref(count), byref(left), byref(data))
        version = data[0] if count.value else 0
        if data:
            X.XFree(data)
        return version

    def pointer(self):
        """Return the button state, the position and the program below that takes drops."""
        root, child, x, y, wx, wy, mask = c_ulong(), c_ulong(), c_int(), c_int(), c_int(), c_int(), c_uint()
        X.XQueryPointer(self.d, c_ulong(self.root), byref(root), byref(child), byref(x), byref(y), byref(wx), byref(wy),
                        byref(mask))
        window = child.value
        while window:
            if self.office(window):
                window = None
                break
            if self.aware(window):
                break
            X.XTranslateCoordinates(self.d, c_ulong(self.root), c_ulong(window), x, y, byref(wx), byref(wy), byref(child))
            window = child.value
        return bool(mask.value & BUTTON1), (x.value, y.value), window or None

    def send(self, message, *data):
        event = Event()
        event.client = ClientMessage(CLIENT_MESSAGE, 0, 1, self.d, self.target, self.atom(message), 32,
                                     (c_long * 5)(self.window, *data))
        X.XSendEvent(self.d, c_ulong(self.target), 0, c_long(0), byref(event))
        X.XFlush(self.d)

    def move(self, target, place):
        if target != self.target:
            if self.target:
                self.send('XdndLeave')
            self.target, self.place, self.accepted, self.waiting = target, None, False, False
            if target:
                self.send('XdndEnter', min(5, self.aware(target)) << 24, self.atom('text/uri-list'))
        if target and place != self.place and not self.waiting:
            self.send('XdndPosition', 0, place[0] << 16 | place[1], 0, self.atom('XdndActionCopy'))
            self.place, self.waiting = place, True

    def files(self):
        return [f for d in sorted(self.dir.glob('[0-9]*')) for f in d.iterdir()]

    def answer(self, request):
        """Hand over the list of files."""
        reply = Event()
        reply.notify = SelectionNotify(SELECTION_NOTIFY, 0, 1, self.d, request.requestor, request.selection,
                                       request.target, request.property or request.target, request.time)
        prop, uris = c_ulong(reply.notify.property), self.atom('text/uri-list')
        if request.target == uris:
            data = ''.join(f.as_uri() + '\r\n' for f in self.files()).encode()
            X.XChangeProperty(self.d, c_ulong(request.requestor), prop, c_ulong(uris), 8, 0, data, len(data))
        elif request.target == self.atom('TARGETS'):
            atoms = (c_ulong * 2)(uris, self.atom('TARGETS'))
            X.XChangeProperty(self.d, c_ulong(request.requestor), prop, c_ulong(ATOM), 32, 0, atoms, 2)
        else:
            reply.notify.property = 0
        X.XSendEvent(self.d, c_ulong(request.requestor), 0, c_long(0), byref(reply))
        X.XFlush(self.d)

    def events(self):
        while X.XPending(self.d):
            event = Event()
            X.XNextEvent(self.d, byref(event))
            if event.type == SELECTION_REQUEST:
                self.requests.append(event)
            elif event.type == CLIENT_MESSAGE and event.client.data[0] == self.target:
                if event.client.message == self.atom('XdndStatus'):
                    self.accepted, self.waiting = bool(event.client.data[1] & 1), False
                elif event.client.message == self.atom('XdndFinished'):
                    self.finished = True
        # A program can ask for the list as soon as the pointer enters it.
        if self.requests and (self.dir / 'ready').exists():
            for event in self.requests:
                self.answer(event.request)
            self.requests.clear()

    def wait(self, condition, seconds):
        end = time.monotonic() + seconds
        while not condition() and time.monotonic() < end:
            self.events()
            time.sleep(.01)
        return condition()

    def run(self):
        out, up, end, ready = (self.dir / name for name in ('out', 'up', 'end', 'ready'))
        # ponytail: From here on KWin takes Escape for itself, so Office does not see it. A later claim would
        # miss Wayland windows on top of an Office window, which X11 does not know about.
        X.XSetSelectionOwner(self.d, c_ulong(self.atom('XdndSelection')), c_ulong(self.window), c_ulong(0))
        target = place = None
        while not end.exists():
            pressed, *now = self.pointer()
            if not pressed:
                break
            place, target = now
            if target:
                out.touch()
            else:
                out.unlink(missing_ok=True)
            self.move(target, place)
            self.events()
            time.sleep(.01)
        if self.pointer()[0] or not out.exists():   # Escape, or a drop in Office
            self.move(None, None)
            return False
        up.touch()
        self.wait(lambda: not self.waiting, 2)
        # The last answer can be older than the target's decision. Ask again.
        self.place = None
        self.move(target, place)
        self.wait(lambda: not self.waiting, 2)
        if self.accepted:
            self.send('XdndDrop', 0, 0)
            # The target may ask the user what to do before it reads the list. KWin reports the end
            # after two seconds, even if Office is still writing the files.
            self.wait(lambda: self.finished and ready.exists() and not self.requests, 60)
        else:
            self.move(None, None)
            self.wait(end.exists, 600)   # Office can still be writing, and "out" keeps it from dropping.
        return self.accepted


def main():
    match = re.fullmatch(r'([A-Za-z]):\\(.*\\ms365-drag-[0-9a-f]+-[0-9a-f]+)', sys.argv[1])
    if not match:
        sys.exit('not a drag directory')
    drive, rest = match.groups()
    directory = Path(os.environ['WINEPREFIX'], 'dosdevices', drive.lower() + ':', *rest.split('\\')).resolve(strict=True)
    # Programs may read a dropped file later. Remove those of earlier days.
    for old in directory.parent.glob('ms365-drag-*'):
        if old.stat().st_mtime < time.time() - 86400:
            shutil.rmtree(old, ignore_errors=True)
    if not Drag(directory).run():
        shutil.rmtree(directory, ignore_errors=True)


if __name__ == '__main__':
    main()
