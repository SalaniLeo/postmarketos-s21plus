#!/bin/sh
# FPS comparison on the phone (GNOME Wayland session): es2gears_wayland (vblank_mode=0) on Panfrost GL vs the same
# binary on Zink over PanVK for SECONDS each, vkcube (mailbox), then vkmark and glmark2-es2-wayland on similar scenes
# (720x1200). vkgears is not used: on GNOME Mobile it blocks in its Wayland event loop and never presents.
# Usage: fps-bench.sh SECONDS [ICD]   (ICD default /tmp/vk/dev/icd.json)
# FPS = presents counted with perf uprobes (eglSwapBuffers in libEGL; wsi_QueuePresentKHR in the driver for vkcube,
# which needs its symbols, see scripts/push-dev.sh) over SECONDS-6 s after a 4 s warm-up. Needs perf on the phone; the probes are added once and stay until reboot.
# Each program runs under script(1) so its stdout is line-buffered; stop is SIGINT, then SIGTERM 3 s later
# (background jobs of a non-interactive sh ignore SIGINT), never SIGKILL. 60 C G3D guard, 45 C cooldown before each.
T=${1:-15}; ICD=${2:-/tmp/vk/dev/icd.json}
ssh user@172.16.42.1 "cd /tmp/vk; export XDG_RUNTIME_DIR=/run/user/10000 WAYLAND_DISPLAY=wayland-0 PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 vblank_mode=0 VK_ICD_FILENAMES=$ICD
g3d() { cat /sys/class/thermal/thermal_zone3/temp; }
cool() { while [ \$(g3d) -gt 45000 ]; do sleep 2; done; }
run() { d=\$1; prog=\$2; shift; cool; script -qfc \"\$*\" /tmp/vk/fps.out > /dev/null 2>&1 & p=\$!; n=0; st=time
  while kill -0 \$p 2>/dev/null; do
    if [ \$(g3d) -ge 60000 ] && [ \$st = time ]; then st=thermal; n=\$((d - 1)); fi
    n=\$((n + 1)); [ \$n -eq \$d ] && pkill -INT -x \$prog; [ \$n -eq \$((d + 3)) ] && pkill -TERM -x \$prog; sleep 1
  done; wait \$p; echo \"stop=\$st\"; }
sudo perf probe -q -d 'probe_libvulkan_panfrost:*' 2>/dev/null; sudo perf probe -q -x \$(dirname $ICD)/libvulkan_panfrost.so wsi_QueuePresentKHR
sudo perf probe -l 2>/dev/null | grep -q eglSwapBuffers || sudo perf probe -q -x /usr/lib/libEGL.so.1 eglSwapBuffers
count() { until P=\$(pgrep -x \$1); do sleep 0.5; done; sleep 4; w=\$(($T - 6)); sudo perf stat -x, -e \$2 -p \$P -- sleep \$w 2>&1 | awk -F, -v w=\$w '/probe/ {printf \"%.0f FPS\", \$1 / w}'; }
fps() { grep -o '= *[0-9.]* FPS' /tmp/vk/fps.out | awk '{print \$2}' | tail -n +2 | sort -n | awk '{a[NR]=\$1} END {if (NR) printf \"median=%.0f FPS (n=%d)\n\", a[int((NR+1)/2)], NR; else print \"no FPS lines\"}'; }
count es2gears_wayland probe_libEGL:eglSwapBuffers > /tmp/vk/c.out & echo \"es2gears GL: \$(run $T es2gears_wayland) \$(cat /tmp/vk/c.out) (printed: \$(fps))\"
export MESA_LOADER_DRIVER_OVERRIDE=zink
count es2gears_wayland probe_libEGL:eglSwapBuffers > /tmp/vk/c.out & echo \"es2gears Zink: \$(run $T es2gears_wayland) \$(cat /tmp/vk/c.out) (printed: \$(fps))\"
unset MESA_LOADER_DRIVER_OVERRIDE
count vkcube probe_libvulkan_panfrost:wsi_QueuePresentKHR > /tmp/vk/c.out & echo \"vkcube VK:  \$(run $T vkcube --wsi wayland --present_mode 1) \$(cat /tmp/vk/c.out)\"
s='-s 720x1200'
run 60 vkmark --winsys wayland -p mailbox \$s -b clear:duration=4 -b vertex:duration=4 -b texture:duration=4 -b shading:duration=4 -b effect2d:duration=4 -b desktop:duration=4 -b cube:duration=4
grep -E 'FPS|Score|rror' /tmp/vk/fps.out | tr -d '\r'
run 60 glmark2-es2-wayland \$s -b clear:duration=4 -b build:duration=4 -b texture:duration=4 -b shading:duration=4 -b effect2d:duration=4 -b desktop:duration=4
grep -E 'FPS|Score|rror' /tmp/vk/fps.out | tr -d '\r'
echo G3D \$(g3d); sudo dmesg | grep -i -E 'panfrost.*(fault|timeout)' | tail -3"
