#!/usr/bin/env python3
"""Phone-side native Vulkan/GL compatibility checks on a private compositor."""
import json, os, subprocess, sys, time
from pathlib import Path

base = Path(sys.argv[1]).resolve()
env = os.environ.copy()
if '--default-driver' in sys.argv[2:]:
    for key in ['VK_DRIVER_FILES', 'VK_ICD_FILENAMES', 'PAN_I_WANT_A_BROKEN_VULKAN_DRIVER']:
        env.pop(key, None)
env.update(json.loads(Path('/home/user/steam-exp/d3d11-lab/headless/session.json').read_text())['environment'])
if env['DISPLAY'] == ':0' or env['WAYLAND_DISPLAY'] != 'wayland-d3d11':
    raise RuntimeError('private compositor required')
results = []
def run(name, command, duration=None, extra=None):
    child_env = env.copy()
    child_env.update(extra or {})
    with (base / (name + '.log')).open('w') as log:
        proc = subprocess.Popen(command, env=child_env, stdout=log, stderr=subprocess.STDOUT)
        if duration:
            deadline = time.monotonic() + duration
            while time.monotonic() < deadline:
                if proc.poll() is not None:
                    raise RuntimeError(name + ' exited early: ' + str(proc.returncode))
                time.sleep(.1)
            proc.terminate()
        code = proc.wait(timeout=30)
    if code not in ([0, -15] if duration else [0]):
        raise RuntimeError(name + ' failed: ' + str(code))
    results.append({'name': name, 'returncode': code, 'passed': True})
    (base / 'compatibility.json').write_text(json.dumps(results, indent=2))
run('offscreen', [str(base / 't2svk-test'), 'compute', 'scratch_batches', 'dispatch_indirect', 'transfer', 'clear_image', 'draw_first_vertex', 'vertex_index', 'draw_indexed', 'instanced', 'instanced_offset', 'draw_indirect', 'draw_indexed_indirect', 'instanced_indirect', 'multi_draw_indirect', 'layered', 'multiview', 'clear_attachments_layered', 'many_draws', 'resubmit', 'simultaneous', 'depth', 'occlusion', 'texture', 'blit', 'depth_reload_equal'])
run('wayland-presentation', [str(base / 't2svk-wsi'), '12'])
run('gles-info', ['es2_info'])
run('gles-gears', [str(base / 'es2gears_wayland')], 5)
run('gles-glmark', ['glmark2-es2-wayland', '--size', '320x240', '--benchmark', 'build:duration=2.0'])
run('gtk-gl', ['gtk4-widget-factory'], 5, {'GSK_RENDERER': 'gl'})
run('gtk-vulkan', ['gtk4-widget-factory'], 5, {'GSK_RENDERER': 'vulkan'})
print(json.dumps(results))
