"""Private freedesktop notification service. Run via dbus-run-session only."""
import subprocess
import sys

try:
    import dbus.service
    from dbus.mainloop.glib import DBusGMainLoop
    from gi.repository import GLib
except ImportError:
    sys.exit(77)

interface = 'org.freedesktop.Notifications'


class Service(dbus.service.Object):
    count = 0

    @dbus.service.method(interface, in_signature='susssasa{sv}i', out_signature='u')
    def Notify(self, app, replace, icon, title, body, actions, hints, timeout):
        assert app == 'test' and title == 'title'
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
client = subprocess.Popen([sys.argv[1], '--private-bus'])


def wait_for_exit():
    if client.poll() is None:
        return True
    loop.quit()
    return False


GLib.timeout_add(30, wait_for_exit)
loop.run()
sys.exit(client.returncode)
