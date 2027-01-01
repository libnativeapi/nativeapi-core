"""Private freedesktop notification service. Run via dbus-run-session only."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

try:
    import dbus.service
    from dbus.mainloop.glib import DBusGMainLoop
    from gi.repository import GLib
except ImportError:
    sys.exit(77)

interface = 'org.freedesktop.Notifications'
omarchy = '--omarchy' in sys.argv


class Service(dbus.service.Object):
    count = 0
    keys = []

    @dbus.service.method(interface, in_signature='', out_signature='ssss')
    def GetServerInformation(self):
        return ('quickshell' if omarchy else 'other', 'test', '', '1.2')

    @dbus.service.method(interface, in_signature='susssasa{sv}i', out_signature='u')
    def Notify(self, app, replace, icon, title, body, actions, hints, timeout):
        assert app == 'test'
        expected_title = 'Async' if self.count == 3 else 'title'
        if omarchy:
            assert re.fullmatch(re.escape(expected_title) + r'\u200b[\ufe00-\ufe0f]{16}', title)
            key = title[len(expected_title):]
            assert key not in self.keys
            self.keys.append(key)
        else:
            assert title == expected_title
        assert replace == (42 if self.count == 1 else 0)
        if self.count < 2:
            assert body == 'sub\n&lt;body&gt;' and hints['suppress-sound']
            assert actions == ['default', 'Open', '0', 'One', '1', 'Two']
        self.count += 1
        if self.count == 2:
            self.ActionInvoked(42, 'default')
            self.ActionInvoked(42, '1')
            self.NotificationClosed(42, 1)
        return 42

    @dbus.service.method(interface, in_signature='u', out_signature='')
    def CloseNotification(self, notification_id):
        assert notification_id == 42
        self.NotificationClosed(42, 3)

    @dbus.service.signal(interface, signature='us')
    def ActionInvoked(self, notification_id, action):
        pass

    @dbus.service.signal(interface, signature='uu')
    def NotificationClosed(self, notification_id, reason):
        pass


DBusGMainLoop(set_as_default=True)
name = dbus.service.BusName(interface, dbus.SessionBus(), do_not_queue=True)
service = Service(name, '/org/freedesktop/Notifications')
loop = GLib.MainLoop()


def wait_for_exit():
    if client.poll() is None:
        return True
    loop.quit()
    return False


with tempfile.TemporaryDirectory() as directory:
    # Exercise both servers with the helper present. A non-Quickshell server
    # must receive the original summary and never run the helper.
    helper = Path(directory) / 'omarchy-shell'
    helper.write_text('#!/bin/sh\nprintf "%s\\n" "$@" >> "$OMARCHY_PATH/args"\n')
    helper.chmod(0o700)
    env = dict(os.environ, OMARCHY_PATH=directory, PATH=directory + os.pathsep + os.environ['PATH'])
    client = subprocess.Popen([sys.argv[1], '--private-bus'], env=env)
    GLib.timeout_add(30, wait_for_exit)
    loop.run()
    if client.returncode:
        sys.exit(client.returncode)
    args = Path(directory) / 'args'
    if omarchy:
        # The client launches the helper asynchronously for Remove() and RemoveAll().
        deadline = time.monotonic() + 2
        lines = []
        while time.monotonic() < deadline:
            if args.exists():
                lines = args.read_text().splitlines()
                if len(lines) >= 6:
                    break
            time.sleep(0.01)
        expected = [
            ['notifications', 'dismiss', service.keys[2]],
            ['notifications', 'dismiss', service.keys[3]],
        ]
        actual = [lines[i:i + 3] for i in range(0, len(lines), 3)]
        assert sorted(actual) == sorted(expected), f'unexpected dismiss args: {actual!r}'
    else:
        assert not args.exists()
