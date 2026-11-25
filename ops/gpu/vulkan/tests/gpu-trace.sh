#!/bin/sh
# Trace panfrost hardware job start/end (dma_fence init/signaled, system-wide) over a whole GSK benchmark of RUNS frames
# with RENDERER (gl|vulkan) and print per-slot GPU busy time per frame (tools/gpu-busy.py). ICD default /tmp/vk/dev/icd.json.
# ENVX="VAR=value ..." adds environment variables on the phone. PIN=1 pins GPU/MIF/big-core min frequencies like gsk-bench.sh. Usage: gpu-trace.sh RENDERER RUNS [--no-download]
R=$1; N=$2; shift 2
ssh user@172.16.42.1 "cd /tmp/vk; export $ENVX XDG_RUNTIME_DIR=/run/user/10000 PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 VK_ICD_FILENAMES=${ICD:-/tmp/vk/dev/icd.json}
F='/sys/class/devfreq/18500000.mali/min_freq /sys/class/devfreq/17000010.devfreq_mif/min_freq /sys/devices/system/cpu/cpufreq/policy4/scaling_min_freq /sys/devices/system/cpu/cpufreq/policy7/scaling_min_freq'
if [ -n '$PIN' ]; then for f in \$F; do cat \$f > /tmp/vk/\$(echo \$f | tr / _); sudo sh -c \"cat \${f%/*}/\$(basename \$f | sed 's/min/max/') > \$f\"; done; fi
perf record -q -a -e dma_fence:dma_fence_init -e dma_fence:dma_fence_signaled -o /tmp/vk/f.data -- gtk4-rendernode-tool benchmark --renderer=$R --runs=$N $* gsk-bench.node > /tmp/vk/bench.out 2>&1
if [ -n '$PIN' ]; then for f in \$F; do sudo sh -c \"cat /tmp/vk/\$(echo \$f | tr / _) > \$f\"; done; fi
echo frames=$N \$(grep -E '^(gl|vulkan)	' /tmp/vk/bench.out | awk '{print \$2}' | tr -d s | sort -n | awk '{a[NR]=\$1} END {print \"median_s=\" a[int((NR+1)/2)]}') >&2
perf script -i /tmp/vk/f.data 2>/dev/null" | python3 "$(dirname "$0")/../tools/gpu-busy.py" $N
