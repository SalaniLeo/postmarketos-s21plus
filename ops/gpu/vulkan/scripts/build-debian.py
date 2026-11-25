#!/usr/bin/env python3
"""Cross-build the experimental driver for Debian or the musl phone system.

Requires a prepared sysroot and the matching Alpine Mesa compiler tools.
The default is glibc; --libc musl uses the Alpine build root as its sysroot.
Downloads nothing and installs nothing. Artifacts stay in the build cache.
"""
import argparse
import os
from pathlib import Path
import subprocess


def write_if_changed(path, text):
    if not path.exists() or path.read_text() != text:
        path.write_text(text)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=Path.home() / ".cache/s21plus-vkbuild")
    parser.add_argument("--jobs", type=int, default=6)
    parser.add_argument("--source", type=Path)
    parser.add_argument("--tools-build", default="build-rel")
    parser.add_argument("--work", type=Path)
    parser.add_argument("--sysroot", type=Path)
    parser.add_argument("--configure-only", action="store_true")
    parser.add_argument("--libc", choices=["glibc", "musl"], default="glibc")
    args = parser.parse_args()
    cache = args.cache.resolve()
    root = cache / "root"
    source = args.source.resolve() if args.source else root / "src/mesa"
    work = args.work.resolve() if args.work else root / ("src/debian-build" if args.libc == "glibc" else "src/system-build")
    work.mkdir(parents=True, exist_ok=True)
    sysroot = args.sysroot.resolve() if args.sysroot else (work / "sysroot" if args.libc == "glibc" else root)
    build = source / ("build-debian" if args.libc == "glibc" else "build-system")
    tools = {
        "mesa_clc": "src/compiler/clc/mesa_clc",
        "vtn_bindgen2": "src/compiler/spirv/vtn_bindgen2",
        "panfrost_compile": "src/panfrost/clc/panfrost_compile",
    }
    required = [sysroot / "usr/include/stdio.h", cache / "ch.sh"]
    if args.libc == "glibc":
        required += [sysroot / "lib/ld-linux-aarch64.so.1", sysroot / "usr/lib/aarch64-linux-gnu/libmvec.so.1"]
    else:
        required += [sysroot / "lib/ld-musl-aarch64.so.1"]
    if not args.configure_only:
        required += [source / args.tools_build / path for path in tools.values()]
    for p in required:
        if not p.is_file():
            parser.error("missing prerequisite: " + str(p))
    bindir = work / "bin"
    bindir.mkdir(exist_ok=True)
    wrapper = bindir / "alpine-tool.py"
    tool_prefix = "/" + str((source / args.tools_build).relative_to(root)) + "/"
    write_if_changed(wrapper, "#!/usr/bin/env python3\n" +
        "import pathlib, re, shlex, subprocess, sys\n" +
        "root = " + repr(str(root)) + "\n" +
        "tools = " + repr(tools) + "\n" +
        "name = pathlib.Path(sys.argv[0]).name\n" +
        "cwd = str(pathlib.Path.cwd())\n" +
        "cwd = cwd[len(root):] if cwd.startswith(root + '/') else '/src/mesa'\n" +
        "argv = [" + repr(tool_prefix) + " + tools[name]] + " +
        "[a.replace(root, '') for a in sys.argv[1:]]\n" +
        "cmd = 'cd ' + shlex.quote(cwd) + ' && ' + shlex.join(argv)\n" +
        "result = subprocess.run([" + repr(str(cache / "ch.sh")) + ", cmd])\n" +
        "if result.returncode == 0 and '--depfile' in sys.argv:\n" +
        "    depfile = pathlib.Path(sys.argv[sys.argv.index('--depfile') + 1])\n" +
        "    text = depfile.read_text()\n" +
        "    # Native tools report their chroot paths; Ninja runs outside it.\n" +
        "    paths = set(re.findall(r'(?<!\\S)(/[^ \\t\\r\\n\\\\]+)', text))\n" +
        "    for path in sorted(paths, key=len, reverse=True):\n" +
        "        host = pathlib.Path(root + path)\n" +
        "        if not path.startswith(root + '/') and host.exists():\n" +
        "            text = text.replace(path, str(host))\n" +
        "    depfile.write_text(text)\n" +
        "raise SystemExit(result.returncode)\n")
    wrapper.chmod(0o755)
    for name in tools:
        p = bindir / name
        if not p.exists():
            p.symlink_to(wrapper.name)
    cross = work / ("aarch64-" + args.libc + ".ini")
    compiler_args = ["--target=" + ("aarch64-linux-gnu" if args.libc == "glibc" else "aarch64-alpine-linux-musl"), "--sysroot=" + str(sysroot),
                     "--gcc-toolchain=" + str(sysroot / "usr")]
    write_if_changed(cross, "[binaries]\n" +
        "c = " + repr(["clang"] + compiler_args) + "\n" +
        "cpp = " + repr(["clang++"] + compiler_args) + "\n" +
        "ar = 'llvm-ar'\nstrip = 'llvm-strip'\npkg-config = 'pkg-config'\n" +
        "[properties]\nneeds_exe_wrapper = true\n" +
        "sys_root = " + repr(str(sysroot)) + "\n" +
        "pkg_config_libdir = " + repr([str(sysroot / p) for p in
            ["usr/lib/aarch64-linux-gnu/pkgconfig", "usr/lib/pkgconfig", "usr/share/pkgconfig"]]) + "\n" +
        "[built-in options]\nc_link_args = ['-fuse-ld=lld']\ncpp_link_args = ['-fuse-ld=lld']\n" +
        "[host_machine]\nsystem = 'linux'\ncpu_family = 'aarch64'\ncpu = 'aarch64'\nendian = 'little'\n")
    env = os.environ.copy()
    env["PATH"] = str(bindir) + os.pathsep + env["PATH"]
    # Alpine supplies pure-Python PyYAML/PLY; native modules are not imported.
    pure = str(root / "usr/lib/python3.14/site-packages")
    env["PYTHONPATH"] = os.pathsep.join(filter(None, [env.get("PYTHONPATH"), pure]))
    if not (build / "build.ninja").exists():
        command = ["meson", "setup", str(build), str(source), "--cross-file", str(cross),
                   "--wrap-mode=nodownload", "-Dbuildtype=release", "-Db_ndebug=true",
                   "-Dvulkan-drivers=panfrost", "-Dgallium-drivers=", "-Dplatforms=wayland,x11",
                   "-Dmesa-clc=system",
                   "-Dprecomp-compiler=system", "-Dllvm=disabled", "-Dglx=disabled",
                   "-Degl=disabled", "-Dgbm=disabled", "-Dopengl=false", "-Dgles1=disabled",
                   "-Dgles2=disabled", "-Dtools=", "-Dvideo-codecs=", "-Dbuild-tests=false",
                   "-Dvulkan-layers=", "-Dlibunwind=disabled", "-Dvalgrind=disabled"]
        if "'panfrost-kmds'" in (source / "meson.options").read_text():
            command.append("-Dpanfrost-kmds=panfrost,panthor")
        subprocess.run(command, env=env, check=True)
    if args.configure_only:
        print(build)
        return
    subprocess.run(["ninja", "-j" + str(args.jobs), "-C", str(build),
                    "src/panfrost/vulkan/libvulkan_panfrost.so"], env=env, check=True)
    print(build / "src/panfrost/vulkan/libvulkan_panfrost.so")


if __name__ == "__main__":
    main()
