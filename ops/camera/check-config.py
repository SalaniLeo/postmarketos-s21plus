from pathlib import Path
import json

root = Path(__file__).resolve().parent
source = Path.home()/Path('.cache/s21plus-kbuild/camera-r22/Proton-a0d73239d600d9ec89e7ac4775d2139d4d61290e')

def config(path):
    return dict(line.split('=', 1) for line in path.read_text().splitlines() if line.startswith('CONFIG_'))

base = config(root / 'config-r22.actual')
effective = config(source / 'out/.config')
changed = {key: effective.get(key) for key, value in base.items() if value == 'y' and effective.get(key) != 'y'}
print(json.dumps({'changed_or_removed_y': changed}, sort_keys=True))
raise SystemExit(bool(changed))
