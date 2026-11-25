#!/usr/bin/env python3
"""Bounded raw G78 counters using the prepared 5.4 UAPI and sparse-core layout.

Temporarily enables only the documented Panfrost counter ioctl switch, restores
its previous value, and disables counters/closes the FD in finally. No register,
clock, permission, thermal, or boot configuration changes are made by this tool.
Counter sampling itself performs the driver's cache maintenance.
"""
import ctypes
import fcntl
import json
import os
from pathlib import Path
import signal
import struct
import sys
import time
import xml.etree.ElementTree as ET

BASE = Path('/home/user/steam-exp/max-fps-lab')
GATE = Path('/sys/module/panfrost/parameters/unstable_ioctls')
# DRM_IOWR(DRM_COMMAND_BASE + 4, 16 bytes), DRM_IOW(... + 6/7, 8 bytes).
GET_PARAM = 0xc0106444
ENABLE = 0x40086446
DUMP = 0x40086447


def main():
    assert os.geteuid() == 0
    pid = int(sys.argv[1])
    assert (Path('/proc') / str(pid) / 'comm').read_text().startswith('Poly Bridge 2')
    env = (Path('/proc') / str(pid) / 'environ').read_bytes().split(b'\0')
    target = dict(e.split('=', 1) for e in json.loads((BASE / 'state.json').read_text())['extra_env'])
    assert ('DISPLAY=' + target['DISPLAY']).encode() in env
    assert ('XAUTHORITY=' + target['XAUTHORITY']).encode() in env
    assert not (BASE / 'guard-abort.json').exists()
    previous_gate = GATE.read_text()
    fd = os.open('/dev/dri/renderD128', os.O_RDWR | os.O_CLOEXEC)
    enabled = False
    result = {'gate_before': previous_gate.strip(), 'samples': []}
    try:
        def param(index):
            data = bytearray(struct.pack('IIQ', index, 0, 0))
            fcntl.ioctl(fd, GET_PARAM, data, True)
            return struct.unpack('IIQ', data)[2]

        props = {key: param(index) for key, index in
                 [('gpu_id', 0), ('shader_present', 2), ('l2_present', 4),
                  ('l2_features', 8), ('mem_features', 11)]}
        assert props['gpu_id'] == 0x9202, props
        n_l2 = ((props['mem_features'] >> 8) & 15) + 1
        core_range = props['shader_present'].bit_length()
        n_blocks = 2 + n_l2 + core_range
        assert n_blocks <= 256
        result['properties'] = props
        result['layout'] = {'l2_count': n_l2, 'core_id_range': core_range,
                            'physical_core_count': props['shader_present'].bit_count(),
                            'buffer_bytes': n_blocks * 256}
        # Match the legacy kernel's fls64(shader_present), not popcount().
        buffer = (ctypes.c_uint32 * (n_blocks * 64))()
        tree = ET.parse(BASE / 'Mali-G78.xml')
        layouts = {b.attrib['type']: {c.attrib['name']: int(c.attrib['index']) for c in b}
                   for b in tree.getroot().findall('CounterBlock')}
        GATE.write_text('1\n')
        fcntl.ioctl(fd, ENABLE, struct.pack('II', 1, 0))
        enabled = True
        os.kill(pid, signal.SIGCONT)
        start = time.monotonic()
        for i in range(4):
            time.sleep(.5)
            fcntl.ioctl(fd, DUMP, struct.pack('Q', ctypes.addressof(buffer)))
            sample = {'time': time.monotonic(), 'gpu_hz':
                      int(Path('/sys/class/devfreq/18500000.mali/cur_freq').read_text()),
                      'front_end': {k: buffer[v] for k, v in layouts['GPU Front-end'].items()},
                      'memory': [{k: buffer[(2+j)*64+v] for k, v in layouts['Memory System'].items()}
                                 for j in range(n_l2)],
                      'cores': {str(j): {k: buffer[(2+n_l2+j)*64+v]
                                for k, v in layouts['Shader Core'].items()}
                                for j in range(core_range) if props['shader_present'] & (1 << j)}}
            result['samples'].append(sample)
        result['elapsed_s'] = time.monotonic() - start
    finally:
        try:
            os.kill(pid, signal.SIGSTOP)
        except ProcessLookupError:
            pass
        try:
            if enabled:
                fcntl.ioctl(fd, ENABLE, struct.pack('II', 0, 0))
        finally:
            os.close(fd)
            GATE.write_text(previous_gate)
            result['gate_after'] = GATE.read_text().strip()
            (BASE / 'hardware-counters.json').write_text(json.dumps(result, indent=2))
    print(json.dumps({'layout': result['layout'], 'gpu_active_raw':
                     [s['front_end']['GPU_ACTIVE'] for s in result['samples']],
                     'gate_restored': result['gate_after'] == result['gate_before']}))


if __name__ == '__main__':
    main()
