from pathlib import Path
import subprocess, tarfile, shutil, re
root=Path(__file__).resolve().parents[2]
w=Path.home()/Path('.cache/s21plus-kbuild/camera-r22')
s=w/'Proton-a0d73239d600d9ec89e7ac4775d2139d4d61290e'
if s.exists(): shutil.rmtree(s)
subprocess.run(['tar','-xf',str(Path.home()/'.cache/s21plus-kbuild/proton/proton.tar.gz'),'-C',str(w)],check=True)
recipe=(root/'kernels/r22/APKBUILD').read_text().split('source="',1)[1].split('"',1)[0]
for name in re.findall(r'^\s*([^\s]+\.patch)\s*$', recipe, re.M):
    p=root/'kernels/r22/patches'/name
    print(name, flush=True)
    subprocess.run(['patch','-p1','--forward','-i',str(p)],cwd=s,check=True,stdout=subprocess.DEVNULL)
p=s/'include/linux/compiler_types.h'; p.write_text(p.read_text().replace('#include <linux/compiler-gcc.h>','/* patched out compiler-gcc.h */'))
for d in ['drivers/sensorhub','drivers/vision','drivers/video/fbdev/exynos/panel/ea8082']:
    for p in (s/d).rglob('Makefile'): p.write_text('# disabled for pmOS\n')
p=s/'drivers/gpu/arm/bv_r38p0/backend/gpu/Kbuild'; p.write_text(p.read_text().replace('backend/gpu/mali_kbase_pm_adaptive.c','backend/gpu/mali_kbase_pm_adaptive.o'))
cache=Path.home()/Path('.local/var/pmbootstrap/cache_apk_x86_64')
for pattern in ['musl-1.*.apk','zlib-[0-9]*.apk','zstd-libs-*.apk']:
    for p in cache.glob(pattern):
        subprocess.run(['tar','-xf',str(p),'-C',str(w/'toolroot')],check=True,stderr=subprocess.DEVNULL)
for p in (w/'toolroot/usr/bin').glob('aarch64-*'):
    t=w/'bin'/p.name
    t.write_text('#!/bin/sh\nunset LD_PRELOAD\nexec '+str(w/'toolroot/lib/ld-musl-x86_64.so.1')+' --library-path '+str(w/'toolroot/usr/lib')+':'+str(w/'toolroot/lib')+' '+str(p)+' "$@"\n'); t.chmod(0o755)
(s/'out').mkdir(exist_ok=True)
(s/'out/.config').write_bytes((root/'ops/camera/config-r22.actual').read_bytes())

pkg=next(cache.glob('devicepkg-dev-*.apk'))
with tarfile.open(pkg) as t:
    (s/'include/linux/compiler-gcc.h').write_bytes(t.extractfile('usr/share/devicepkg-dev/compiler-gcc.h').read())
for p in s.rglob('*'):
    if p.is_file() and p.name in ('Makefile','Makefile.common','Kbuild'):
        text=p.read_text()
        updated=text.replace('-Werror-','-W').replace('-Werror=','-W').replace('-Werror','')
        if updated != text: p.write_text(updated)
