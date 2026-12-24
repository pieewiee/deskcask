#!/usr/bin/python3
"""Run a command against a stand-in for the desktop's notification service: a click, a dismissal, an early end.

Needs its own session bus: dbus-run-session -- outlook-toast.py COMMAND..."""
import subprocess
import sys
from pathlib import Path

import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

NAME = 'org.freedesktop.Notifications'


class Desktop(dbus.service.Object):
    action = ''
    seen = []
    closed = []

    @dbus.service.method(NAME, out_signature='as')
    def GetCapabilities(self):
        return ['actions', 'body', 'body-markup']

    @dbus.service.method(NAME, out_signature='ssss')
    def GetServerInformation(self):
        return 'test', 'test', '1', '1.2'

    @dbus.service.method(NAME, in_signature='susssasa{sv}i', out_signature='u')
    def Notify(self, app, replaces, icon, title, body, actions, hints, timeout):
        self.seen.append((str(app), str(title), str(body), list(map(str, actions)), str(hints['desktop-entry']),
                          Path(str(hints['image-path'])).read_bytes()))
        if self.action != 'leave':
            GLib.timeout_add(300, self.answer, len(self.seen))
        return len(self.seen)

    def answer(self, number):
        if self.action == 'click':
            self.ActionInvoked(number, 'default')
        self.NotificationClosed(number, 2)

    @dbus.service.method(NAME, in_signature='u')
    def CloseNotification(self, number):
        self.closed.append(int(number))

    @dbus.service.signal(NAME, signature='us')
    def ActionInvoked(self, number, action):
        pass

    @dbus.service.signal(NAME, signature='uu')
    def NotificationClosed(self, number, reason):
        pass


dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus = dbus.SessionBus()
name = dbus.service.BusName(NAME, bus)
desktop = Desktop(bus, '/org/freedesktop/Notifications')
loop = GLib.MainLoop()
for Desktop.action in ('click', 'wait', 'leave'):
    process = subprocess.Popen([*sys.argv[1:], Desktop.action])
    GLib.child_watch_add(process.pid, lambda pid, status: (setattr(desktop, 'status', status), loop.quit()))
    loop.run()
    assert desktop.status == 0, f'status {desktop.status}'
expected = ('Outlook', 'Tëst & <Absender>', 'Betreff &lt;b&gt;1&lt;/b&gt; &amp; C:\\neu\n-Vorschau',
            ['default', 'Open'], 'ms365-outlook', b'picture')
assert desktop.seen == [expected] * 3, desktop.seen
assert desktop.closed[-1:] == [3], desktop.closed
print('Notification test passed')
