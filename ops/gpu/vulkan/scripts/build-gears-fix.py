#!/usr/bin/env python3
"""Build patched Mesa demos 9.0.0 from its unpacked upstream source in the cache."""
from pathlib import Path
import os, shlex, subprocess
r=Path.home()/'.cache/s21plus-vkbuild/root'
s=r/'src/mesa-demos-9.0.0'
p=s/'src/egl/eglut/eglut_wayland.c'
if '&& d->seat.keyboard)' not in p.read_text():
    subprocess.run(['patch','-p1','-i',str(Path(__file__).resolve().parents[1]/'tests/mesa-demos-headless-keyboard.patch')],cwd=s,check=True)
env=os.environ.copy()
env.update(PKG_CONFIG_SYSROOT_DIR=str(r),PKG_CONFIG_LIBDIR=str(r/'usr/lib/pkgconfig'))
flags=shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs','egl','glesv2','libdecor-0','xkbcommon','wayland-client','wayland-egl'],env=env,text=True))
out=r/'src/system-r11-tests/es2gears_wayland';out.parent.mkdir(exist_ok=True)
cmd=['clang','--target=aarch64-alpine-linux-musl','--sysroot='+str(r),'--gcc-toolchain='+str(r/'usr'),'-fuse-ld=lld','-O2','-g','-D_GNU_SOURCE','-I'+str(s/'src/egl/eglut'),'-I'+str(s/'src/util')]+[str(s/x) for x in ['src/egl/eglut/eglut.c','src/egl/eglut/eglut_wayland.c','src/egl/opengles2/es2gears.c','src/util/matrix.c']]+flags+['-lm','-o',str(out)]
subprocess.run(cmd,check=True)
print(out)
