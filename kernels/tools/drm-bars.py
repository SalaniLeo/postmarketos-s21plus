#!/usr/bin/env python3
# drm-bars.py: draw colour bars on the first connected DRM connector via dumb buffer + SETCRTC, hold N seconds.
import os, sys, fcntl, struct, ctypes, mmap, time
fd = os.open("/dev/dri/card0", os.O_RDWR)
def ioc(req, buf):
    fcntl.ioctl(fd, req, buf, True); return buf
def arr(n, t=ctypes.c_uint32): return (t * max(n, 1))()
res = bytearray(64); ioc(0xC04064A0, res)
nf, nc, nco, ne = struct.unpack_from("<4I", res, 32)
crtcs, conns, encs, fbs = arr(nc), arr(nco), arr(ne), arr(nf)
res = bytearray(struct.pack("<4Q8I", ctypes.addressof(fbs), ctypes.addressof(crtcs), ctypes.addressof(conns), ctypes.addressof(encs), nf, nc, nco, ne, 0, 0, 0, 0))
ioc(0xC04064A0, res)
print("crtcs", list(crtcs)[:nc], "connectors", list(conns)[:nco])
cid = conns[0]
c = bytearray(80); struct.pack_into("<I", c, 48, cid); ioc(0xC05064A7, c)
nm, npr, nen = struct.unpack_from("<3I", c, 32)
modes, props, pv, en = (ctypes.c_char * (68 * max(nm, 1)))(), arr(npr), arr(npr, ctypes.c_uint64), arr(nen)
c = bytearray(struct.pack("<4Q12I", ctypes.addressof(en), ctypes.addressof(modes), ctypes.addressof(props), ctypes.addressof(pv), nm, npr, nen, 0, cid, 0, 0, 0, 0, 0, 0, 0))
ioc(0xC05064A7, c)
mode = bytes(modes[:68]); hd, vd = struct.unpack_from("<H", mode, 4)[0], struct.unpack_from("<H", mode, 14)[0]
print("mode", hd, vd, "name", mode[36:].split(b"\0")[0])
crtc = crtcs[0]
cd = bytearray(struct.pack("<4I", vd, hd, 32, 0) + bytes(16)); ioc(0xC02064B2, cd)
h, pitch, size = struct.unpack_from("<I", cd, 16)[0], struct.unpack_from("<I", cd, 20)[0], struct.unpack_from("<Q", cd, 24)[0]
fb = bytearray(struct.pack("<7I", 0, hd, vd, pitch, 32, 24, h)); ioc(0xC01C64AE, fb)
fbid = struct.unpack_from("<I", fb, 0)[0]
md = bytearray(struct.pack("<IIQ", h, 0, 0)); ioc(0xC01064B3, md)
off = struct.unpack_from("<Q", md, 8)[0]
m = mmap.mmap(fd, size, mmap.MAP_SHARED, mmap.PROT_READ | mmap.PROT_WRITE, offset=off)
bars = [0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff, 0xff000000, 0xffffff00]
row = b"".join(struct.pack("<I", bars[x * 6 // hd]) for x in range(hd)); row += bytes(pitch - len(row))
m[:pitch * vd] = row * vd
setc = (ctypes.c_uint32 * 1)(cid)
cr = bytearray(struct.pack("<QIIIIIII", ctypes.addressof(setc), 1, crtc, fbid, 0, 0, 0, 1) + mode)
ioc(0xC06864A2, cr)
print("modeset ok, holding"); sys.stdout.flush()
time.sleep(int(sys.argv[1]) if len(sys.argv) > 1 else 30)
