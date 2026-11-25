#!/usr/bin/env python3
"""Restore a backup made by install-debian-default.py; run with sudo on phone."""
import json
import os
from pathlib import Path
import shutil
import sys

root = Path('/home/user/steam-exp/debian')
backup = Path(sys.argv[1]).resolve()
assert os.geteuid() == 0
manifest = json.loads((backup / 'manifest.json').read_text())
for name, existed in manifest.items():
    path = Path(name)
    relative = path.relative_to(root)
    if existed:
        saved = backup / relative
        assert saved.is_file()
        temporary = path.with_name(path.name + '.rollback')
        shutil.copy2(saved, temporary)
        os.replace(temporary, path)
    else:
        path.unlink(missing_ok=True)
print(json.dumps({'restored': str(backup)}))
