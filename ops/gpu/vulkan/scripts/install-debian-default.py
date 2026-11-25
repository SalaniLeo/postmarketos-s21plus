#!/usr/bin/env python3
"""Install the matching glibc driver and Steam defaults; run with sudo on phone."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import time

root = Path('/home/user/steam-exp/debian')
staged = Path('/home/user/system-d3d11-r11')
source = root / 'home/user/.local/lib/t2s-d3d11/libvulkan_panfrost.so'
expected = '91b026c116f9e80e8442fd6fd50ceab574da11fbccfba8e939585ef5146ddd0c'
assert os.geteuid() == 0
assert hashlib.sha256(source.read_bytes()).hexdigest() == expected
wrapper = root / 'home/user/box64-run.sh'
helper = root / 'home/user/.local/lib/t2s-d3d11/env.sh'
old_helper = helper.read_text()
line = 'export VK_DRIVER_FILES="$_t2s_d3d11_runtime/icd.json"\n'
assert old_helper.count(line) == 1
lib = root / 'usr/local/lib/t2s-vulkan/libvulkan_panfrost.so'
icd = root / 'etc/vulkan/icd.d/t2s_panvk_icd.aarch64.json'
backup = staged / ('debian-backup-' + str(time.time_ns()))
backup.mkdir()
manifest = {}
for p in [wrapper, helper, lib, icd]:
    relative = p.relative_to(root)
    manifest[str(p)] = p.exists()
    if p.exists():
        dest = backup / relative
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(p, dest)
(backup / 'manifest.json').write_text(json.dumps(manifest, indent=2))
lib.parent.mkdir(parents=True, exist_ok=True)
shutil.copy2(source, lib.with_suffix('.new'))
os.replace(lib.with_suffix('.new'), lib)
icd.parent.mkdir(parents=True, exist_ok=True)
icd.write_text(json.dumps({'file_format_version':'1.0.1','ICD':{'library_path':'/usr/local/lib/t2s-vulkan/libvulkan_panfrost.so','library_arch':'64','api_version':'1.3.354'}}, indent=2)+'\n')
# Preserve the user's ownership and mode on the launcher and environment helper.
wrapper.write_bytes((staged / 'box64-run.sh').read_bytes())
helper.write_text(old_helper.replace(line, '# Vulkan uses the system ICD; explicit caller overrides remain supported.\n'))
result = {'backup':str(backup),'library':str(lib),'icd':str(icd),'sha256':expected,'dxvk_default':True}
(staged / 'debian-deployment.json').write_text(json.dumps(result, indent=2))
print(json.dumps(result))
