#!/bin/sh
# es2gears_wayland (vblank_mode=0) on Panfrost GL and on Zink over each ICD, frequencies pinned (GPU/MIF/big cores
# min=max, restored after), 45 C cooldown before and 60 C guard during each run, ROUNDS rounds alternating.
# FPS = eglSwapBuffers uprobe count over 8 s after 3 s warm-up. Stop: SIGTERM (SIGINT is ignored by background jobs).
# Usage: gears-pinned.sh ROUNDS ICD...
N=$1; shift
ssh user@172.16.42.1 "cd /tmp/vk; export XDG_RUNTIME_DIR=/run/user/10000 WAYLAND_DISPLAY=wayland-0 PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 vblank_mode=0
g3d() { cat /sys/class/thermal/thermal_zone3/temp; }
sudo perf probe -l 2>/dev/null | grep -q eglSwapBuffers || sudo perf probe -q -x /usr/lib/libEGL.so.1 eglSwapBuffers
F='/sys/class/devfreq/18500000.mali/min_freq /sys/class/devfreq/17000010.devfreq_mif/min_freq /sys/devices/system/cpu/cpufreq/policy4/scaling_min_freq /sys/devices/system/cpu/cpufreq/policy7/scaling_min_freq'
for f in \$F; do cat \$f > /tmp/vk/\$(echo \$f | tr / _); done
pin() { for f in \$F; do sudo sh -c \"cat \${f%/*}/\$(basename \$f | sed 's/min/max/') > \$f\"; done; }
unpin() { for f in \$F; do sudo sh -c \"cat /tmp/vk/\$(echo \$f | tr / _) > \$f\"; done; }
one() { while [ \$(g3d) -gt 45000 ]; do sleep 2; done; pin
  es2gears_wayland > /dev/null 2>&1 & p=\$!; sleep 3
  perf stat -x, -e probe_libEGL:eglSwapBuffers -p \$p -o /tmp/vk/gp.txt -- sleep 8 & s=\$!
  while kill -0 \$s 2>/dev/null; do [ \$(g3d) -ge 60000 ] && { echo -n 'THERMAL '; kill -TERM \$p; }; sleep 1; done
  kill -TERM \$p 2>/dev/null; wait \$p; unpin; awk -F, '/probe/ {printf \"%.0f FPS\n\", \$1 / 8}' /tmp/vk/gp.txt; }
for r in \$(seq $N); do
  echo \"round \$r GL: \$(one)\"
  for icd in $*; do echo \"round \$r Zink \$icd: \$(VK_ICD_FILENAMES=\$icd MESA_LOADER_DRIVER_OVERRIDE=zink one)\"; done
done; unpin"
