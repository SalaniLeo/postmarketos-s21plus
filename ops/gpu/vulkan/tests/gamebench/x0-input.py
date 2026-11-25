#!/usr/bin/env python3
# XTest key/click on the gamescope Xwayland :0 (input only; no screen reads). Usage: key KEYSYM | click X Y
import ctypes as C, os, sys, time
os.environ['DISPLAY'] = ':0'
X = C.CDLL('libX11.so.6'); T = C.CDLL('libXtst.so.6')
X.XOpenDisplay.restype = C.c_void_p
d = C.c_void_p(X.XOpenDisplay(None))
if not d.value:
    sys.exit('cannot open :0')
if sys.argv[1] == 'key':
    code = X.XKeysymToKeycode(d, X.XStringToKeysym(sys.argv[2].encode()))
    T.XTestFakeKeyEvent(d, code, 1, 0); X.XSync(d, 0); time.sleep(0.15)
    T.XTestFakeKeyEvent(d, code, 0, 0); X.XSync(d, 0)
elif sys.argv[1] == 'click':
    T.XTestFakeMotionEvent(d, -1, int(sys.argv[2]), int(sys.argv[3]), 0); X.XSync(d, 0); time.sleep(0.2)
    T.XTestFakeButtonEvent(d, 1, 1, 0); X.XSync(d, 0); time.sleep(0.15)
    T.XTestFakeButtonEvent(d, 1, 0, 0); X.XSync(d, 0)
X.XCloseDisplay(d)
