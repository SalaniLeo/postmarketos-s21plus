#!/usr/bin/env python3
"""Patch a COPY of the aarch64 Android Mesa 26.0 Panfrost model table."""
import argparse
from pathlib import Path
import re
import struct


def patched(data):
    if data[:5] != b'\x7fELF\x02' or struct.unpack_from('<H', data, 18)[0] != 183:
        raise ValueError('Expected aarch64 ELF64')
    header = struct.pack('<IIII', 0x90010000, 0xff0f0000, 0, 0)
    tail = struct.pack('<IIIIIIII', 0, 16384, 8192, 2, 4, 32, 0, 0)
    anchors = list(re.finditer(re.escape(header) + b'.{16}' + re.escape(tail), data, re.S))
    if len(anchors) != 1:
        raise ValueError('Expected exactly one known Mesa 26.0 G57 model table')
    first = anchors[0].start()
    off = first + 64
    expected = struct.pack('<I', 0x90030000) + data[first + 4:first + 64]
    if data[off:off + 64] != expected:
        raise ValueError('Unexpected adjacent G57 model layout; refusing patch')
    out = bytearray(data)
    struct.pack_into('<I', out, off, 0x92020000)
    assert sum(a != b for a, b in zip(data, out)) == 2
    return bytes(out), off


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('destination', type=Path)
    args = parser.parse_args()
    if args.source.resolve() == args.destination.resolve():
        parser.error('Use a separate destination; original must remain untouched')
    data, off = patched(args.source.read_bytes())
    # Exclusive create prevents accidentally overwriting a backup/candidate.
    with args.destination.open('xb') as f:
        f.write(data)
    print(f'Patched G78 model at {off:#x}; 2 bytes changed')
