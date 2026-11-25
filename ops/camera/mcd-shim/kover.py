import sys, struct
def sections(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'\x7fELF' and d[4] == 2 and d[5] == 1
    shoff, = struct.unpack_from('<Q', d, 0x28)
    shentsize, shnum, shstrndx = struct.unpack_from('<HHH', d, 0x3a)
    sh = [struct.unpack_from('<IIQQQQIIQQ', d, shoff + i * shentsize) for i in range(shnum)]
    so = sh[shstrndx][4]
    out = {}
    for s in sh:
        n = d[so + s[0]:d.index(b'\0', so + s[0])].decode()
        out[n] = d[s[4]:s[4] + s[5]] if s[1] != 8 else b''
    return out
def versions(path):
    v = sections(path).get('__versions', b'')
    r = {}
    for i in range(0, len(v), 64):
        crc, = struct.unpack_from('<Q', v, i)
        r[v[i + 8:i + 64].split(b'\0')[0].decode()] = crc
    return r
def modinfo(path):
    return [x.decode() for x in sections(path).get('.modinfo', b'').split(b'\0') if x]
if __name__ == '__main__':
    cmd = sys.argv[1]
    for p in sys.argv[2:]:
        if cmd == 'versions':
            for k, c in versions(p).items(): print('0x%08x\t%s\t%s' % (c, k, p))
        elif cmd == 'modinfo':
            for x in modinfo(p): print(p, x)
        elif cmd == 'sections':
            print(p, ' '.join(sections(p)))
