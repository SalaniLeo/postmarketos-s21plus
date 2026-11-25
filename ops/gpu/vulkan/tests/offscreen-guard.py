#!/usr/bin/env python3
"""Phone-side offscreen test guard; writes evidence without clearing dmesg.

Usage: offscreen-guard.py --icd FILE --output DIRECTORY --seconds 120 -- COMMAND [ARG...]
Never changes the display, clocks, permissions, installed ICD or audio settings.
"""
import argparse
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import time


def kernel_log():
    return subprocess.check_output(["sudo", "-n", "dmesg"], text=True)


def matching_clients(filters, comm_prefix=None):
    """Find explicitly scoped Wine clients, which can leave the launcher's group."""
    if not filters:
        return {}
    clients = {}
    for proc in Path("/proc").iterdir():
        if not proc.name.isdigit():
            continue
        try:
            env = set((proc / "environ").read_bytes().split(b"\0"))
            stat = (proc / "stat").read_text().split(") ", 1)[1].split()
            if comm_prefix and not (proc / "comm").read_text().startswith(comm_prefix):
                continue
            if stat[0] != "Z" and all(f.encode() in env for f in filters):
                clients[int(proc.name)] = stat[19]
        except (FileNotFoundError, ProcessLookupError, PermissionError):
            pass
    return clients


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--icd", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--seconds", type=float, default=120)
    parser.add_argument("--driver-debug", default="sync")
    parser.add_argument("--client-env", action="append", default=[],
                        help="Exact environment entries scoping detached test clients (at least two)")
    parser.add_argument("--client-comm-prefix")
    parser.add_argument("--stderr-stop-pattern", help="Stop on a known fatal runtime error")
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    stderr_stop = re.compile(args.stderr_stop_pattern) if args.stderr_stop_pattern else None
    command = args.command[1:] if args.command[:1] == ["--"] else args.command
    if not command or args.seconds <= 0 or not args.icd.is_file():
        parser.error("require a command, positive duration and existing ICD")
    if args.client_env and (len(args.client_env) < 2 or
                           any("=" not in f or not f.split("=", 1)[1] for f in args.client_env)):
        parser.error("require at least two nonempty exact client environment entries")
    args.output.mkdir(parents=True, exist_ok=False)
    before = kernel_log()
    (args.output / "dmesg-before.txt").write_text(before)
    old_lines = set(before.splitlines())
    sensors = [d / "temp" for d in Path("/sys/class/thermal").glob("thermal_zone*")
               if (d / "type").read_text().strip() == "G3D"]
    if len(sensors) != 1:
        raise RuntimeError("require exactly one G3D temperature sensor")
    temperature = lambda: int(sensors[0].read_text())
    maximum = temperature()
    if maximum >= 60000:
        raise RuntimeError("GPU already at the 60 C test limit")
    env = os.environ.copy()
    for name in ("DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY", "VK_DRIVER_FILES",
                 "VK_ICD_FILENAMES", "VK_INSTANCE_LAYERS", "VK_LAYER_PATH"):
        env.pop(name, None)
    env.update(VK_DRIVER_FILES=str(args.icd.resolve()),
               PAN_I_WANT_A_BROKEN_VULKAN_DRIVER="1", PANVK_DEBUG=args.driver_debug)
    faults = re.compile(r"panfrost.*(?:fault|timeout)|Unhandled Page fault", re.I)
    start = time.monotonic()
    reason = None
    terminated_clients = []
    with (args.output / "stdout.txt").open("w") as stdout, \
         (args.output / "stderr.txt").open("w") as stderr:
        proc = subprocess.Popen(command, stdout=stdout, stderr=stderr, env=env,
                                start_new_session=True)
        last_log_check = start
        while proc.poll() is None:
            now = time.monotonic()
            maximum = max(maximum, temperature())
            if maximum >= 60000:
                reason = "thermal"
            elif now - start >= args.seconds:
                reason = "deadline"
            elif stderr_stop:
                with (args.output / "stderr.txt").open("rb") as current:
                    current.seek(max(0, current.seek(0, 2) - 16384))
                    if stderr_stop.search(current.read().decode(errors="replace")):
                        reason = "stderr_pattern"
            if now - last_log_check >= 1:
                new_lines = [line for line in kernel_log().splitlines() if line not in old_lines]
                if any(faults.search(line) for line in new_lines):
                    reason = "gpu_fault"
                last_log_check = now
            if reason:
                # PanVK drains queued work on SIGTERM. No SIGKILL fallback.
                clients = matching_clients(args.client_env, args.client_comm_prefix)
                for pid, identity in sorted(clients.items(), key=lambda item: int(item[1]), reverse=True):
                    try:
                        stat = (Path("/proc") / str(pid) / "stat").read_text().split(") ", 1)[1].split()
                        if stat[19] == identity:
                            os.kill(pid, signal.SIGTERM)
                            terminated_clients.append(pid)
                    except (FileNotFoundError, ProcessLookupError):
                        pass
                try:
                    os.killpg(proc.pid, signal.SIGTERM)
                except ProcessLookupError:
                    pass
                try:
                    proc.wait(timeout=30)
                except subprocess.TimeoutExpired:
                    reason += "_still_running"
                break
            time.sleep(0.1)
    after = kernel_log()
    (args.output / "dmesg-after.txt").write_text(after)
    new_lines = [line for line in after.splitlines() if line not in old_lines]
    (args.output / "dmesg-new.txt").write_text("\n".join(new_lines) + "\n")
    new_faults = [line for line in new_lines if faults.search(line)]
    result = {"command": command, "icd": str(args.icd.resolve()),
              "driver_debug": args.driver_debug,
              "returncode": proc.poll(), "stop_reason": reason,
              "max_gpu_millicelsius": maximum, "gpu_faults": new_faults,
              "elapsed_seconds": time.monotonic() - start, "pid": proc.pid,
              "terminated_clients": terminated_clients,
              "remaining_clients": matching_clients(args.client_env, args.client_comm_prefix),
              "output": str(args.output.resolve())}
    (args.output / "result.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result))
    return 0 if proc.poll() == 0 and reason is None and not new_faults else 1


if __name__ == "__main__":
    sys.exit(main())
