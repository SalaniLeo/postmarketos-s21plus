#!/usr/bin/env python3
# pack-dtbh.py IN.dtb OUT : wrap one DTB in the Samsung DTBH container S-Boot expects
# (mkdtboimg layout: 32-byte header, one 32-byte entry, custom1 = 0xff000000; file padded to the 2048-byte page,
# header total_size excludes the padding).
import struct, sys
dtb = open(sys.argv[1], 'rb').read()
hdr_size, entry_size, count, entries_off, page = 0x20, 0x20, 1, 0x20, 0x800
dt_off = hdr_size + entry_size * count
total = dt_off + len(dtb)
header = struct.pack('>8I', 0xd7b7ab1e, total, hdr_size, entry_size, count, entries_off, page, 0)
entry = struct.pack('>8I', len(dtb), dt_off, 0, 0, 0, 0xff000000, 0, 0)
out = header + entry + dtb
out += bytes(-len(out) % page)
open(sys.argv[2], 'wb').write(out)
