#!/usr/bin/env python3
"""Phone-side paired offscreen benchmarks with temporary, restored clocks."""
import argparse
import json
import os
from pathlib import Path
import signal
import statistics
import subprocess
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--label", required=True)
    parser.add_argument("--baseline", required=True, type=Path)
    parser.add_argument("--candidate", required=True, type=Path)
    parser.add_argument("--rounds", type=int, default=3)
    args = parser.parse_args()
    if not args.label.replace("-", "").isalnum() or not 1 <= args.rounds <= 10:
        parser.error("require an alphanumeric/hyphen label and 1..10 rounds")
    base = Path("/home/user/steam-exp/d3d11-lab")
    chroot = Path("/home/user/steam-exp/debian")
    out = base / ("paired-" + args.label)
    out.mkdir(exist_ok=False)
    prefixes = {"baseline": args.baseline, "candidate": args.candidate}
    for prefix in prefixes.values():
        assert prefix.is_absolute() and (chroot / prefix.relative_to("/") / "icd.json").is_file()
    controls = {
        Path("/sys/class/devfreq/18500000.mali/max_freq"): "403000000",
        Path("/sys/class/devfreq/18500000.mali/min_freq"): "403000000",
        Path("/sys/devices/system/cpu/cpufreq/policy4/scaling_max_freq"): "1560000",
        Path("/sys/devices/system/cpu/cpufreq/policy4/scaling_min_freq"): "1560000",
    }
    before = {str(p): p.read_text().strip() for p in controls}
    (out / "clocks-before.json").write_text(json.dumps(before, indent=2) + "\n")

    def write(path, value):
        subprocess.run(["sudo", "-n", "tee", str(path)], input=value + "\n",
                       text=True, capture_output=True, check=True)

    def interrupted(signum, frame):
        raise KeyboardInterrupt("benchmark interrupted")

    signal.signal(signal.SIGTERM, interrupted)
    signal.signal(signal.SIGINT, interrupted)
    cases = [("draw-static", 1024, 48), ("draw-push", 1024, 48),
             ("draw-static-once", 1024, 48), ("draw-push-once", 1024, 48),
             ("resubmit", 512, 48), ("allocate", 1048576, 24),
             ("allocate", 4194304, 16)]
    rows = []
    try:
        for p, value in controls.items():
            write(p, value)
        for round_index in range(args.rounds):
            order = ["baseline", "candidate"] if round_index % 2 == 0 else ["candidate", "baseline"]
            for mode, size, samples in cases:
                for role in order:
                    panel = Path("/sys/class/drm/card0-DSI-1/dpms").read_text().strip()
                    if panel != "Off":
                        raise RuntimeError("phone screen must remain off")
                    prefix = prefixes[role]
                    run = out / f"{round_index}-{mode}-{size}-{role}"
                    command = ["python3", str(base / "offscreen-guard.py"),
                               "--icd", str(chroot / prefix.relative_to("/") / "icd.json"),
                               "--output", str(run), "--seconds", "30", "--driver-debug", "", "--",
                               "/home/user/steam-exp/enter.sh", "env", "-u", "DISPLAY", "-u", "WAYLAND_DISPLAY",
                               "VK_DRIVER_FILES=" + str(prefix / "icd.json"), "PANVK_DEBUG=",
                               "taskset", "-c", "4", "/home/user/d3d11-build/t2svk-bench",
                               mode, str(size), str(samples)]
                    result = subprocess.run(command, text=True, capture_output=True, timeout=50)
                    if result.returncode:
                        raise RuntimeError(result.stdout + result.stderr)
                    data = [json.loads(line) for line in (run / "stdout.txt").read_text().splitlines()
                            if line.startswith("{")]
                    assert len(data) == samples
                    for row in data:
                        row.update(role=role, round=round_index, size=size)
                    rows.extend(data)
                    print(json.dumps({"run": str(run), "samples": len(data)}), flush=True)
        (out / "samples.json").write_text(json.dumps(rows, indent=2) + "\n")
        summary = []
        for mode, size, _ in cases:
            entry = {"case": mode, "size": size}
            for role in prefixes:
                data = [r for r in rows if r["case"] == mode and r["size"] == size and r["role"] == role]
                fields = [key for key in data[0] if key.endswith("_ns")]
                entry[role] = {key: {"median": statistics.median(r[key] for r in data),
                                     "p95": sorted(r[key] for r in data)[int(.95 * (len(data) - 1))]}
                               for key in fields}
            summary.append(entry)
        (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
        print(json.dumps({"output": str(out), "summary": summary}), flush=True)
    finally:
        # Lower the minima first so restoring a lower original maximum is valid.
        for p in reversed(list(controls)):
            write(p, before[str(p)])
        immediate = {str(p): p.read_text().strip() for p in controls}
        after = immediate
        # The effective minimum can briefly exceed its requested setting when
        # restoring the maximum. Allow the readback to settle before checking.
        deadline = time.monotonic() + 5
        while after != before and time.monotonic() < deadline:
            time.sleep(.1)
            after = {str(p): p.read_text().strip() for p in controls}
        restored = {"before": before, "observed_immediately": immediate,
                    "after": after, "restored": after == before}
        (out / "clocks-restored.json").write_text(json.dumps(restored, indent=2) + "\n")
        assert restored["restored"], restored


if __name__ == "__main__":
    main()
