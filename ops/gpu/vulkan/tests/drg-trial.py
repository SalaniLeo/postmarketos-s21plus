#!/usr/bin/env python3
"""Run a private DRG diagnostic variant, restoring test settings and clocks."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

ROOT = Path('/home/user/steam-exp/debian')
BUILD = ROOT / 'home/user/d3d11-build'
CONFIG = ROOT / 'home/user/.local/share/Steam/steamapps/common/Deep Rock Galactic/FSD/Saved/Config'


def clients_alive():
    for p in Path('/proc').iterdir():
        if not p.name.isdigit():
            continue
        try:
            if (p / 'comm').read_text().startswith('FSD') and (p / 'stat').read_text().split(') ', 1)[1][0] != 'Z':
                return True
        except FileNotFoundError:
            pass
    return False


def snapshot():
    return {str(p.relative_to(CONFIG)): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in CONFIG.rglob('*') if p.is_file()}


def restore(trial):
    if clients_alive():
        raise RuntimeError('game still running; refusing to restore its configuration')
    state = json.loads((trial / 'config-state.json').read_text())
    archive = trial / 'generated-config'
    for p in list(CONFIG.rglob('*')):
        if not p.is_file():
            continue
        rel = str(p.relative_to(CONFIG))
        if state.get(rel) == hashlib.sha256(p.read_bytes()).hexdigest():
            continue
        dest = archive / rel
        if dest.exists():
            raise RuntimeError('archive collision: ' + str(dest))
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.move(str(p), dest)
    for rel in state:
        p = CONFIG / rel
        if not p.exists():
            p.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(trial / 'config-before' / rel, p)
    if snapshot() != state:
        raise RuntimeError('configuration restoration mismatch')
    (trial / 'config-restored.json').write_text(json.dumps({'restored': True}))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', default='game-r7')
    parser.add_argument('--label', required=True)
    parser.add_argument('--setting', action='append', default=[])
    parser.add_argument('--seconds', type=int, default=300)
    parser.add_argument('--panvk-debug')
    parser.add_argument('--driver-prefix', help='Isolated driver directory under d3d11-build')
    parser.add_argument('--renderer', choices=['panvk', 'cpu-wined3d'], default='panvk',
                        help='Software WineD3D is a correctness control, not a retained fallback')
    parser.add_argument('--auto-ui', action='store_true')
    parser.add_argument('--vanilla-engine', action='store_true',
                        help='Use the original Engine.ini instead of the low-memory test settings')
    parser.add_argument('--capture-render-targets', action='store_true')
    parser.add_argument('--enable-audio-engine', action='store_true',
                        help='Remove -nosound for a diagnostic; hardware amplifiers remain muted')
    parser.add_argument('--engine-setting', action='append', default=[],
                        help='Temporary KEY=VALUE under Engine.ini SystemSettings')
    parser.add_argument('--steam-launch-layer', action='store_true')
    parser.add_argument('--input-check', action='store_true')
    args = parser.parse_args()
    if args.capture_render_targets and (not args.auto_ui or args.panvk_debug != 'noafbc'):
        parser.error('capture requires --auto-ui and --panvk-debug noafbc')
    if any(not re.fullmatch(r'[A-Za-z0-9_.]+=[A-Za-z0-9_.+-]+', s) for s in args.engine_setting):
        parser.error('invalid temporary engine setting')
    if args.driver_prefix:
        if not re.fullmatch(r'[a-zA-Z0-9_-]+', args.driver_prefix):
            parser.error('invalid driver prefix')
        driver = BUILD / args.driver_prefix
        if not (driver / 'icd.json').is_file() or not (driver / 'libvulkan_panfrost.so').is_file():
            parser.error('missing isolated driver')
    if not all(re.fullmatch(r'[a-zA-Z0-9_-]+', value) for value in [args.base, args.label]):
        parser.error('invalid trial name')
    if clients_alive():
        raise RuntimeError('another DRG process is running')
    base = BUILD / args.base
    engine = base / 'generated-config/WindowsNoEditor/Engine.ini'
    engine_data = engine.read_bytes() if engine.exists() else (CONFIG / 'WindowsNoEditor/Engine.ini').read_bytes()
    restore(base)
    trial = BUILD / args.label
    trial.mkdir()
    shutil.copytree(CONFIG, trial / 'config-before')
    (trial / 'config-state.json').write_text(json.dumps(snapshot(), indent=2))
    shutil.copytree(CONFIG.parent / 'SaveGames', trial / 'saves-before')
    config = CONFIG / 'WindowsNoEditor/Engine.ini'
    config.parent.mkdir(parents=True, exist_ok=True)
    if not args.vanilla_engine:
        config.write_bytes(engine_data)
    if args.engine_setting:
        existing = config.read_text() if config.exists() else ''
        config.write_text(existing + '\n[SystemSettings]\n' + '\n'.join(args.engine_setting) + '\n')
    (trial / 'dxvk.conf').write_text((base / 'dxvk.conf').read_text() + '\n' + '\n'.join(args.setting) + '\n')
    spec = json.loads((base / 'launch.json').read_text())
    replace = lambda value: value.replace(args.base, args.label).replace('candidate-r7-game', 'candidate-' + args.label)
    command = [replace(s) for s in spec['command']]
    if args.enable_audio_engine:
        command = [s for s in command if s != '-nosound']
    if args.steam_launch_layer:
        proton = [i for i, s in enumerate(command) if s.endswith('/proton')]
        if len(proton) != 1 or command[proton[0] - 1] != 'python3':
            raise RuntimeError('unexpected Proton command shape')
        command[proton[0] - 1] = '/home/user/box64-run.sh'
    command[command.index('--seconds') + 1] = str(args.seconds)
    extra = [replace(s) for s in spec['environment']]
    if args.driver_prefix:
        driver = BUILD / args.driver_prefix
        command[command.index('--icd') + 1] = str(driver / 'icd.json')
        extra = [s for s in extra if not s.startswith('VK_DRIVER_FILES=')]
        extra.append('VK_DRIVER_FILES=' + str(driver / 'icd.json').removeprefix(str(ROOT)))
        (trial / 'driver.json').write_text(json.dumps({
            'prefix': args.driver_prefix,
            'sha256': hashlib.sha256((driver / 'libvulkan_panfrost.so').read_bytes()).hexdigest()
        }, indent=2))
    if args.panvk_debug is not None:
        extra = [s for s in extra if not s.startswith('PANVK_DEBUG=')] + ['PANVK_DEBUG=' + args.panvk_debug]
        command[command.index('--driver-debug') + 1] = args.panvk_debug
    if args.renderer == 'cpu-wined3d':
        extra = [s for s in extra if not s.startswith(('PROTON_USE_WINED3D=', 'VK_DRIVER_FILES='))]
        extra += ['PROTON_USE_WINED3D=1', 'LIBGL_ALWAYS_SOFTWARE=1',
                  'GALLIUM_DRIVER=llvmpipe', 'LP_NUM_THREADS=4']
    if args.steam_launch_layer:
        extra = [s for s in extra if not s.startswith(('PROTON_USE_WINED3D=', 'VK_DRIVER_FILES='))]
    capture_args = []
    if args.input_check:
        capture_args += ['--input-check']
    if args.capture_render_targets:
        capture_dir = trial / 'capture'
        capture_dir.mkdir()
        extra.append('PANVK_LAB_CAPTURE_DIR=' + str(capture_dir).removeprefix(str(ROOT)))
        capture_args += ['--capture-dir', str(capture_dir)]
    env = os.environ.copy()
    env['EXTRA_ENV'] = ' '.join(extra)
    (trial / 'launch.json').write_text(json.dumps({'command': command, 'environment': extra}, indent=2))
    settings = [(Path('/sys/class/devfreq/18500000.mali/max_freq'), '403000000')]
    settings += [(Path('/sys/devices/system/cpu/cpufreq') / ('policy' + str(n)) / 'scaling_max_freq', v)
                 for n, v in [(0, '1482000'), (4, '1560000'), (7, '1560000')]]
    original = {str(p): p.read_text() for p, _ in settings}
    (trial / 'clocks-before.json').write_text(json.dumps(original, indent=2))
    ui = None
    silent_sink = None
    try:
        for name in ['Left AMP Mute', 'Right AMP Mute']:
            subprocess.run(['amixer', '-c', '0', 'cset', 'name=' + name, 'Muted'],
                           check=True, stdout=subprocess.DEVNULL)
        if args.enable_audio_engine:
            # Give the engine a working audio clock without routing samples
            # to the phone. Keep the user's default sink unchanged.
            if not Path('/run/user/10000/pulse/native').is_socket():
                raise RuntimeError('PulseAudio socket unavailable for the silent audio control')
            sink_name = 't2s_drg_' + args.label
            silent_sink = subprocess.check_output([
                'pactl', 'load-module', 'module-null-sink', 'sink_name=' + sink_name
            ], text=True).strip()
            if not silent_sink.isdigit():
                raise RuntimeError('invalid private null-sink module id')
            extra += ['PULSE_SERVER=unix:/run/user/10000/pulse/native', 'PULSE_SINK=' + sink_name]
            env['EXTRA_ENV'] = ' '.join(extra)
            (trial / 'launch.json').write_text(json.dumps({'command': command, 'environment': extra}, indent=2))
            (trial / 'audio-control.json').write_text(json.dumps({
                'module': int(silent_sink), 'sink_name': sink_name, 'physical_route': False
            }))
        for p, value in settings:
            subprocess.run(['sudo', '-n', 'tee', str(p)], input=value + '\n', text=True,
                           check=True, stdout=subprocess.DEVNULL)
        if args.auto_ui:
            ui = subprocess.Popen(['python3', '/home/user/steam-exp/d3d11-lab/drg-ui.py', '--trial', str(trial),
                                   '--timeout', str(max(1, args.seconds - 10)), *capture_args],
                                  stdout=(trial / 'ui.log').open('w'), stderr=subprocess.STDOUT)
        rc = subprocess.run(command, env=env).returncode
        (trial / 'guard-return.json').write_text(json.dumps({'returncode': rc}))
    finally:
        if ui is not None and ui.poll() is None:
            ui.terminate()
            ui.wait(timeout=5)
        for p, value in original.items():
            subprocess.run(['sudo', '-n', 'tee', p], input=value, text=True, check=True,
                           stdout=subprocess.DEVNULL)
        restored = {p: Path(p).read_text() for p in original}
        (trial / 'clocks-restored.json').write_text(json.dumps({'restored': restored == original, 'values': restored}))
        restore(trial)
        if silent_sink is not None:
            modules = subprocess.check_output(['pactl', 'list', 'short', 'modules'], text=True)
            matching = [line for line in modules.splitlines()
                        if line.split('\t', 1)[0] == silent_sink and
                        'module-null-sink' in line and 'sink_name=' + sink_name in line]
            if len(matching) != 1:
                raise RuntimeError('private null-sink identity changed; refusing to unload')
            subprocess.run(['pactl', 'unload-module', silent_sink], check=True)
            (trial / 'audio-control-restored.json').write_text(json.dumps({'removed': True}))


if __name__ == '__main__':
    main()
