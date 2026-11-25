#!/usr/bin/python3 -I
# Relabel the second Mali-G57 entry (9,0,3) of the chroot Mesa as the G78 (9,2,2).
# Like pmaports/.../t2s-mesa-g78.py, but layout-agnostic: finds a (9,0,1) entry
# followed one entry later by a (9,0,3) entry whose remaining bytes are identical.
import glob, os, struct, sys
G57A = struct.pack("<II", 0x90001, 0)
G57B = struct.pack("<II", 0x90003, 0)
G78 = struct.pack("<II", 0x90202, 0)
root = sys.argv[1] if len(sys.argv) > 1 else "/home/user/steam-exp/debian"
for path in glob.glob(root + "/usr/lib/aarch64-linux-gnu/libgallium-*.so"):
    d = bytearray(open(path, "rb").read())
    if G78 in d:
        print(path, "already has a G78 entry"); continue
    hits = []
    for size in (56, 64, 72):
        i = d.find(G57A)
        while i >= 0:
            j = i + size
            if d[j:j + 8] == G57B and d[i + 8:i + size] == d[j + 8:j + size]:
                hits.append(j)
            i = d.find(G57A, i + 1)
    if len(hits) != 1:
        print(path, "table not found", hits); continue
    d[hits[0]:hits[0] + 8] = G78
    tmp = path + ".g78tmp"
    open(tmp, "wb").write(d)
    os.chmod(tmp, 0o755)
    os.rename(tmp, path)
    print(path, "patched at", hex(hits[0]))
