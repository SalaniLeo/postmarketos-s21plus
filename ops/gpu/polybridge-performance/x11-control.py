#!/usr/bin/env python3
import ctypes as C
import json
import os
from pathlib import Path
import struct
import sys
import time
import zlib


env_file = os.environ.get('T2S_X11_ENV_FILE', '/home/user/steam-exp/perf-bench/extra-env.json')
for entry in json.loads(Path(env_file).read_text()):
    key, value = entry.split('=', 1)
    os.environ[key] = value
if os.environ['DISPLAY'] == ':0':
    raise RuntimeError('This helper only controls the isolated benchmark display')

X = C.CDLL('libX11.so.6')
T = C.CDLL('libXtst.so.6')
UL = C.c_ulong
P = C.c_void_p


class Attributes(C.Structure):
    _fields_ = [('x', C.c_int), ('y', C.c_int), ('width', C.c_int),
                ('height', C.c_int), ('border_width', C.c_int), ('depth', C.c_int),
                ('visual', P), ('root', UL), ('klass', C.c_int),
                ('bit_gravity', C.c_int), ('win_gravity', C.c_int),
                ('backing_store', C.c_int), ('backing_planes', UL),
                ('backing_pixel', UL), ('save_under', C.c_int),
                ('colormap', UL), ('map_installed', C.c_int),
                ('map_state', C.c_int), ('all_event_masks', C.c_long),
                ('your_event_mask', C.c_long), ('do_not_propagate_mask', C.c_long),
                ('override_redirect', C.c_int), ('screen', P)]


class Image(C.Structure):
    _fields_ = [('width', C.c_int), ('height', C.c_int), ('xoffset', C.c_int),
                ('format', C.c_int), ('data', P), ('byte_order', C.c_int),
                ('bitmap_unit', C.c_int), ('bitmap_bit_order', C.c_int),
                ('bitmap_pad', C.c_int), ('depth', C.c_int),
                ('bytes_per_line', C.c_int), ('bits_per_pixel', C.c_int),
                ('red_mask', UL), ('green_mask', UL), ('blue_mask', UL)]


X.XOpenDisplay.argtypes = [C.c_char_p]
X.XOpenDisplay.restype = P
X.XDefaultRootWindow.argtypes = [P]
X.XDefaultRootWindow.restype = UL
X.XQueryTree.argtypes = [P, UL, C.POINTER(UL), C.POINTER(UL),
                        C.POINTER(C.POINTER(UL)), C.POINTER(C.c_uint)]
X.XFetchName.argtypes = [P, UL, C.POINTER(P)]
X.XGetWindowAttributes.argtypes = [P, UL, C.POINTER(Attributes)]
X.XFree.argtypes = [P]
X.XGetImage.argtypes = [P, UL, C.c_int, C.c_int, C.c_uint, C.c_uint, UL, C.c_int]
X.XGetImage.restype = C.POINTER(Image)
X.XDestroyImage.argtypes = [C.POINTER(Image)]
X.XSetInputFocus.argtypes = [P, UL, C.c_int, UL]
X.XRaiseWindow.argtypes = [P, UL]
X.XFlush.argtypes = [P]
X.XSync.argtypes = [P, C.c_int]
X.XCloseDisplay.argtypes = [P]
X.XStringToKeysym.argtypes = [C.c_char_p]
X.XStringToKeysym.restype = UL
X.XKeysymToKeycode.argtypes = [P, UL]
X.XKeysymToKeycode.restype = C.c_uint
T.XTestFakeMotionEvent.argtypes = [P, C.c_int, C.c_int, C.c_int, UL]
T.XTestFakeButtonEvent.argtypes = [P, C.c_uint, C.c_int, UL]
T.XTestFakeKeyEvent.argtypes = [P, C.c_uint, C.c_int, UL]

display = X.XOpenDisplay(None)
if not display:
    raise RuntimeError('Cannot open isolated benchmark X server')
root = X.XDefaultRootWindow(display)


def windows(window, level=0):
    a = Attributes()
    if X.XGetWindowAttributes(display, window, C.byref(a)):
        name = P()
        X.XFetchName(display, window, C.byref(name))
        title = C.string_at(name).decode(errors='replace') if name.value else ''
        if name.value:
            X.XFree(name)
        if a.map_state == 2:
            print(json.dumps({'window': window, 'title': title, 'x': a.x, 'y': a.y,
                              'width': a.width, 'height': a.height, 'level': level}))
    if level >= 3:
        return
    r, p, children, count = UL(), UL(), C.POINTER(UL)(), C.c_uint()
    if X.XQueryTree(display, window, C.byref(r), C.byref(p), C.byref(children), C.byref(count)):
        for i in range(count.value):
            windows(children[i], level + 1)
        if children:
            X.XFree(children)


def chunk(kind, data):
    return struct.pack('!I', len(data)) + kind + data + struct.pack('!I', zlib.crc32(kind + data))


command = sys.argv[1]
try:
    if command == 'list':
        windows(root)
    elif command == 'pixels':
        window = int(sys.argv[2], 0)
        a = Attributes()
        if not X.XGetWindowAttributes(display, window, C.byref(a)):
            raise RuntimeError('Window not found')
        im = X.XGetImage(display, window, 0, 0, a.width, a.height, UL(-1).value, 2)
        if not im:
            raise RuntimeError('Cannot read private window')
        try:
            if (im.contents.bits_per_pixel, im.contents.byte_order) != (32, 0):
                raise RuntimeError('Unexpected pixel format')
            raw = C.string_at(im.contents.data, im.contents.bytes_per_line * im.contents.height)
            pixels = []
            for point in sys.argv[3:]:
                x, y = map(int, point.split(','))
                if not (0 <= x < a.width and 0 <= y < a.height):
                    raise RuntimeError('Point outside window')
                offset = y * im.contents.bytes_per_line + x * 4
                pixels.append([raw[offset + 2], raw[offset + 1], raw[offset]])
            print(json.dumps({'width': a.width, 'height': a.height, 'pixels': pixels}))
        finally:
            X.XDestroyImage(im)
    elif command == 'shot':
        window = int(sys.argv[2], 0)
        a = Attributes()
        if not X.XGetWindowAttributes(display, window, C.byref(a)):
            raise RuntimeError('Window not found')
        image = X.XGetImage(display, window, 0, 0, a.width, a.height, UL(-1).value, 2)
        if not image:
            raise RuntimeError('No image from benchmark window')
        try:
            im = image.contents
            if (im.bits_per_pixel, im.byte_order, im.red_mask, im.green_mask, im.blue_mask) != (32, 0, 0xff0000, 0xff00, 0xff):
                raise RuntimeError('Unexpected X11 pixel format')
            raw = C.string_at(im.data, im.bytes_per_line * im.height)
            rgb = bytearray(im.width * im.height * 3)
            for y in range(im.height):
                row = raw[y * im.bytes_per_line:y * im.bytes_per_line + im.width * 4]
                start = y * im.width * 3
                rgb[start:start + im.width * 3:3] = row[2::4]
                rgb[start + 1:start + im.width * 3:3] = row[1::4]
                rgb[start + 2:start + im.width * 3:3] = row[0::4]
            rows = b''.join(b'\0' + rgb[y * im.width * 3:(y + 1) * im.width * 3] for y in range(im.height))
            data = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('!IIBBBBB', im.width, im.height, 8, 2, 0, 0, 0))
            data += chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b'')
            Path(sys.argv[3]).write_bytes(data)
            checks = []
            if im.width == 1280 and im.height == 720:
                for x, y in [(640, 100), (640, 373), (640, 427)]:
                    offset = (y * im.width + x) * 3
                    checks.append(list(rgb[offset:offset + 3]))
            print(json.dumps({'path': sys.argv[3], 'width': im.width, 'height': im.height,
                              'check_pixels': checks}))
        finally:
            X.XDestroyImage(image)
    elif command == 'click':
        T.XTestFakeMotionEvent(display, -1, int(sys.argv[2]), int(sys.argv[3]), 0)
        X.XSync(display, 0)
        time.sleep(0.25)
        T.XTestFakeButtonEvent(display, 1, 1, 0)
        X.XSync(display, 0)
        time.sleep(0.25)
        T.XTestFakeButtonEvent(display, 1, 0, 0)
        X.XSync(display, 0)
    elif command in ('key', 'hold'):
        code = X.XKeysymToKeycode(display, X.XStringToKeysym(sys.argv[2].encode()))
        if not code:
            raise RuntimeError('Unknown key')
        duration = 0.25 if command == 'key' else int(sys.argv[3]) / 1000
        if not 0 < duration <= 3:
            raise RuntimeError('Key duration must be between 1 and 3000 ms')
        T.XTestFakeKeyEvent(display, code, 1, 0)
        X.XSync(display, 0)
        try:
            time.sleep(duration)
        finally:
            T.XTestFakeKeyEvent(display, code, 0, 0)
            X.XSync(display, 0)
    elif command == 'focus':
        window = int(sys.argv[2], 0)
        X.XRaiseWindow(display, window)
        X.XSetInputFocus(display, window, 1, 0)
        X.XFlush(display)
    else:
        raise RuntimeError('Unknown command')
finally:
    X.XCloseDisplay(display)
