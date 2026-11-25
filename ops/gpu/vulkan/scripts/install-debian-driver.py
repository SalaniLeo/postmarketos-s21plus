#!/usr/bin/env python3
"""Install a glibc PanVK build as the Debian (Steam/Proton) system driver; run with sudo on the phone.
Usage: sudo python3 install-debian-driver.py NEW.so SHA256
Replaces /usr/local/lib/t2s-vulkan/libvulkan_panfrost.so (system ICD) and the copy in
~/.local/lib/t2s-d3d11 of the Debian root, after backing both up. Rollback: rollback-debian-default.py BACKUP."""
import hashlib, json, os, shutil, sys, time
from pathlib import Path

src, expected = Path(sys.argv[1]), sys.argv[2]
assert os.geteuid() == 0
assert hashlib.sha256(src.read_bytes()).hexdigest() == expected, 'sha256 mismatch'
root = Path('/home/user/steam-exp/debian')
staged = Path('/home/user/system-d3d11-r11')
targets = [root / 'usr/local/lib/t2s-vulkan/libvulkan_panfrost.so',
           root / 'home/user/.local/lib/t2s-d3d11/libvulkan_panfrost.so']
icd = root / 'etc/vulkan/icd.d/t2s_panvk_icd.aarch64.json'
assert icd.exists() and all(t.exists() for t in targets)
backup = staged / ('debian-backup-' + str(time.time_ns()))
manifest = {}
for p in targets + [icd]:
    dest = backup / p.relative_to(root)
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(p, dest)
    manifest[str(p)] = True
(backup / 'manifest.json').write_text(json.dumps(manifest, indent=2))
for t in targets:
    st = t.stat()
    tmp = t.with_suffix('.new')
    shutil.copyfile(src, tmp)
    os.chown(tmp, st.st_uid, st.st_gid)
    os.chmod(tmp, st.st_mode)
    os.replace(tmp, t)
os.sync()
for t in targets:
    assert hashlib.sha256(t.read_bytes()).hexdigest() == expected
result = {'backup': str(backup), 'targets': [str(t) for t in targets], 'sha256': expected}
(staged / 'debian-deployment.json').write_text(json.dumps(result, indent=2))
print(json.dumps(result))
