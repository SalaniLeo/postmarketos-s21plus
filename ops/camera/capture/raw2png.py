#!/usr/bin/env python3
# raw2png.py in.raw out.png W H stride (stride >= 2*W: 16-bit LE unpacked) [pattern=GRBG (3J1)]
# CSIS U10BIT_PACK (LSB-first 10-bit bitstream, 4 px / 5 bytes; not MIPI RAW10 order) -> half-res RGB PNG (2x2 bayer binning, gray-world WB, gamma). numpy only.
import sys, zlib, struct
import numpy as np

src, dst, w, h, stride = sys.argv[1], sys.argv[2], *map(int, sys.argv[3:6])
pat = sys.argv[6] if len(sys.argv) > 6 else "GRBG"

if stride >= w * 2:  # 16-bit little-endian unpacked (GW2 path)
    img = np.fromfile(src, "<u2")[: stride // 2 * h].reshape(h, stride // 2)[:, :w].astype(np.float32)
else:
    b = np.fromfile(src, np.uint8)[: stride * h].reshape(h, stride)[:, : w * 5 // 4]
    g = b.reshape(h, w // 4, 5).astype(np.uint64)
    x = sum(g[:, :, i] << np.uint64(8 * i) for i in range(5))
    img = np.stack([(x >> np.uint64(10 * i)) & np.uint64(0x3FF) for i in range(4)], -1).reshape(h, w).astype(np.float32)

sites = {pat[0]: img[0::2, 0::2], pat[1]: img[0::2, 1::2], pat[2]: img[1::2, 0::2], pat[3]: img[1::2, 1::2]}
q = {"R": sites["R"], "B": sites["B"]}
g = [v for k, v in zip(pat, [img[0::2, 0::2], img[0::2, 1::2], img[1::2, 0::2], img[1::2, 1::2]]) if k == "G"]
gch = (g[0] + g[1]) / 2
rgb = np.stack([q["R"], gch, q["B"]], -1) - 64
rgb = np.clip(rgb, 0, None)
print("channel means (black-subtracted):", rgb.reshape(-1, 3).mean(0))
rgb *= rgb[..., 1].mean() / np.maximum(rgb.reshape(-1, 3).mean(0), 1e-3)
rgb /= max(np.percentile(rgb, 99.5), 1)
out = (np.clip(rgb, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)

H, W = out.shape[:2]
raw = b"".join(b"\0" + out[y].tobytes() for y in range(H))
chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
open(dst, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
                      + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))
print("wrote", dst, W, "x", H)
