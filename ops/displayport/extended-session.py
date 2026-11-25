#!/usr/bin/python3
"""Keep a local Mutter virtual monitor alive while forwarding it to DisplayPort."""
from gi.repository import Gio, GLib
from pathlib import Path
import os
import signal
import subprocess
import sys
from session_environment import ensure_graphical_bus

ensure_graphical_bus()

pidfile = Path(os.environ.get('XDG_RUNTIME_DIR', f'/run/user/{os.getuid()}')) / 't2s-dp-extended.pid'
if pidfile.exists():
    try:
        previous = int(pidfile.read_text())
        if b'/extended-session.py' in Path(f'/proc/{previous}/cmdline').read_bytes():
            sys.exit(f'Extended desktop already running (PID {previous}).')
    except (OSError, ValueError):
        pass

bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
loop = GLib.MainLoop()
child = None
session = None
desktop_configured = False


def desktop_primary():
    """Use mobile shell's native primary-monitor size detection."""
    global desktop_configured
    if desktop_configured:
        return
    destination = 'org.gnome.Mutter.DisplayConfig'
    path = '/org/gnome/Mutter/DisplayConfig'
    state = bus.call_sync(destination, path, destination, 'GetCurrentState',
                          None, None, Gio.DBusCallFlags.NONE, -1, None).unpack()
    active = {monitor[0][0]: mode[0] for monitor in state[1]
              for mode in monitor[1] if mode[-1].get('is-current')}
    external = [monitor[0][0] for monitor in state[1]
                if monitor[0][0].startswith('Meta-') and any(
                    mode[1:3] == (3440, 1440) and mode[-1].get('is-current')
                    for mode in monitor[1])]
    if len(external) != 1:
        return
    target = external[0]
    monitors = [(logical[0], logical[1], logical[2], logical[3],
                 any(spec[0] == target for spec in logical[5]),
                 [(spec[0], active[spec[0]], {}) for spec in logical[5]])
                for logical in state[2]]
    bus.call_sync(destination, path, destination, 'ApplyMonitorsConfig',
                  GLib.Variant('(uua(iiduba(ssa{sv}))a{sv})',
                               (state[0], 1, monitors, {})),
                  None, Gio.DBusCallFlags.NONE, -1, None)
    desktop_configured = True
    print('External monitor primary: GNOME desktop layout enabled', flush=True)


def call(path, interface, method, args=None):
    return bus.call_sync('org.gnome.Mutter.ScreenCast', path, interface, method,
                         args, None, Gio.DBusCallFlags.NONE, -1, None).unpack()


def stream_added(connection, sender, path, interface, name, parameters):
    global child
    node = parameters.unpack()[0]
    print(f'Virtual desktop PipeWire node {node}', flush=True)
    child = subprocess.Popen([str(Path(__file__).with_name('dp-extended')), str(node)])


def check_child():
    if child is not None and child.poll() is not None:
        print(f'Display forwarding exited: {child.returncode}', flush=True)
        loop.quit()
        return False
    if child is not None:
        try:
            desktop_primary()
        except GLib.Error as error:
            print(f'Waiting to configure desktop layout: {error.message}', flush=True)
    return True


def stop(signum, frame):
    loop.quit()


try:
    pidfile.write_text(str(os.getpid()) + '\n')
    session = call('/org/gnome/Mutter/ScreenCast', 'org.gnome.Mutter.ScreenCast',
                   'CreateSession', GLib.Variant('(a{sv})', ({},)))[0]
    stream = call(session, 'org.gnome.Mutter.ScreenCast.Session', 'RecordVirtual',
                  GLib.Variant('(a{sv})', ({'is-platform': GLib.Variant('b', True),
                                            'cursor-mode': GLib.Variant('u', 1)},)))[0]
    bus.signal_subscribe('org.gnome.Mutter.ScreenCast', 'org.gnome.Mutter.ScreenCast.Stream',
                         'PipeWireStreamAdded', stream, None, Gio.DBusSignalFlags.NONE, stream_added)
    signal.signal(signal.SIGINT, stop)
    signal.signal(signal.SIGTERM, stop)
    call(session, 'org.gnome.Mutter.ScreenCast.Session', 'Start')
    GLib.timeout_add_seconds(1, check_child)
    loop.run()
finally:
    pidfile.unlink(missing_ok=True)
    if child is not None and child.poll() is None:
        child.terminate()
        child.wait(timeout=10)
    if session is not None and not bus.is_closed():
        try:
            call(session, 'org.gnome.Mutter.ScreenCast.Session', 'Stop')
        except GLib.Error as error:
            # Logout can remove the remote session before its client exits.
            print(f'Screen-cast session already closed: {error.message}', flush=True)
