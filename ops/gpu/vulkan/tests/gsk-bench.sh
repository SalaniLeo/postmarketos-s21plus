#!/bin/sh
# GSK benchmark on the phone: gtk4-rendernode-tool on tests/gsk-bench.node (copied to /tmp/vk), GL vs Vulkan.
# Usage: gsk-bench.sh RUNS [ICD...]   (ICD default /tmp/vk/dev/icd.json; NODL=1 adds --no-download runs)
# PIN=1: pin GPU, MIF and big-core minimum frequencies to max during the run (restored after) to remove DVFS noise.
# Prints per renderer: median, min, max of the per-frame times. Stops (SIGINT) at the 60 C G3D guard.
N=${1:-30}; shift
[ $# -eq 0 ] && set -- /tmp/vk/dev/icd.json
ssh user@172.16.42.1 "cd /tmp/vk; export XDG_RUNTIME_DIR=/run/user/10000 PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1
stat() { awk '{print \$2}' | tr -d s | sort -n | awk '{a[NR]=\$1} END {if (NR) printf \"n=%d median=%.4f min=%.4f max=%.4f\n\", NR, a[int((NR+1)/2)], a[1], a[NR]}'; }
guard() { while [ \$(cat /sys/class/thermal/thermal_zone3/temp) -lt 60000 ]; do sleep 1; kill -0 \$1 2>/dev/null || return; done; echo THERMAL; kill -INT \$1; }
run() { \"\$@\" > /tmp/vk/bench.out 2>&1 & p=\$!; guard \$p & g=\$!; wait \$p; kill \$g 2>/dev/null; grep -E '^(gl|vulkan)	' /tmp/vk/bench.out | stat; }
F='/sys/class/devfreq/18500000.mali /sys/class/devfreq/17000010.devfreq_mif'; C='/sys/devices/system/cpu/cpufreq/policy4 /sys/devices/system/cpu/cpufreq/policy7'
if [ -n '$PIN' ]; then
  for d in \$F; do cat \$d/min_freq > /tmp/vk/\$(basename \$d).min; sudo sh -c \"cat \$d/max_freq > \$d/min_freq\"; done
  for c in \$C; do cat \$c/scaling_min_freq > /tmp/vk/\$(basename \$c).min; sudo sh -c \"cat \$c/scaling_max_freq > \$c/scaling_min_freq\"; done
fi
for dl in '' ${NODL:+--no-download}; do
  echo \"gl \$dl: \$(run gtk4-rendernode-tool benchmark --renderer=gl --runs=$N \$dl gsk-bench.node)\"
  for icd in $*; do echo \"vk \$icd \$dl: \$(VK_ICD_FILENAMES=\$icd run gtk4-rendernode-tool benchmark --renderer=vulkan --runs=$N \$dl gsk-bench.node)\"; done
done
if [ -n '$PIN' ]; then
  for d in \$F; do sudo sh -c \"cat /tmp/vk/\$(basename \$d).min > \$d/min_freq\"; done
  for c in \$C; do sudo sh -c \"cat /tmp/vk/\$(basename \$c).min > \$c/scaling_min_freq\"; done
fi
echo G3D \$(cat /sys/class/thermal/thermal_zone3/temp); sudo dmesg | grep -i -E 'panfrost.*(fault|timeout)' | tail -3"
