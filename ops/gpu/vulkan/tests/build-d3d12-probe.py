#!/usr/bin/env python3
"""Build a Windows D3D12 device probe using installed LLVM tools."""
import argparse
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--arch", choices=["x86_64", "aarch64"], default="x86_64")
args = parser.parse_args()
machine, target = ("i386:x86-64", "x86_64-pc-windows-msvc") if args.arch == "x86_64" else ("arm64", "aarch64-pc-windows-msvc")
work = Path.home() / ".cache/s21plus-vkbuild/root/src/debian-build/d3d12-probe" / args.arch
work.mkdir(parents=True, exist_ok=True)
source = Path(__file__).with_name("d3d12-device-probe.c").resolve()
for dll, exports in {"d3d12": ["D3D12CreateDevice"], "dxgi": ["CreateDXGIFactory1"],
                     "kernel32": ["GetStdHandle", "WriteFile", "ExitProcess", "GetEnvironmentVariableA",
                                  "CreateFileA", "CloseHandle"]}.items():
    definition = work / (dll + ".def")
    definition.write_text("LIBRARY " + dll + ".dll\nEXPORTS\n" + "\n".join(exports) + "\n")
    subprocess.run(["llvm-dlltool", "-m", machine, "-d", str(definition), "-l",
                    str(work / (dll + ".lib"))], check=True)
obj = work / "probe.obj"
subprocess.run(["clang", "--target=" + target, "-O2", "-Wall", "-Wextra",
                "-ffreestanding", "-fno-stack-protector", "-c", str(source), "-o", str(obj)], check=True)
exe = work / "d3d12-device-probe.exe"
subprocess.run(["lld-link", "/machine:" + ("x64" if args.arch == "x86_64" else "arm64"), "/entry:mainCRTStartup", "/subsystem:console",
                "/nodefaultlib", "/out:" + str(exe), str(obj), str(work / "d3d12.lib"), str(work / "dxgi.lib"),
                str(work / "kernel32.lib")], check=True)
print(exe)
