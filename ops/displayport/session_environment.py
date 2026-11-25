"""Find the existing user's GNOME bus when invoked over SSH."""
import os
from pathlib import Path


def ensure_graphical_bus():
    if 'DBUS_SESSION_BUS_ADDRESS' in os.environ:
        return
    for proc in Path('/proc').iterdir():
        if not proc.name.isdigit():
            continue
        try:
            if proc.stat().st_uid != os.getuid() or (proc / 'comm').read_text().strip() != 'gnome-shell':
                continue
            for entry in (proc / 'environ').read_bytes().split(b'\0'):
                if entry.startswith(b'DBUS_SESSION_BUS_ADDRESS='):
                    os.environ['DBUS_SESSION_BUS_ADDRESS'] = entry.split(b'=', 1)[1].decode()
                    return
        except OSError:
            continue
    raise RuntimeError('No running GNOME session found; log in and unlock the phone first.')
