#!/bin/sh
# Phone side, in /tmp/vk/cts: run caselist NAME.txt with the opt-in PanVK, PANVK_DEBUG=sync by default.
# Writes NAME.results ("test status reason"), resumes after a crash (status Crash), pauses at G3D >= 60 C until
# < 45 C and retries the interrupted test, stops (exit 3) at the first panfrost fault/timeout in dmesg.
# Clients are stopped with SIGTERM (SIGINT is ignored by background jobs of a non-interactive sh), never SIGKILL.
N=$1; rem=$N.rem; R=$N.results
cd "$(dirname "$0")"; cp "$N.txt" "$rem"; : > "$R"
export VK_ICD_FILENAMES=${ICD:-/usr/share/t2s-vulkan/icd.json} PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 PANVK_DEBUG=${PANVK_DEBUG-sync}
export XDG_RUNTIME_DIR=${RUNDIR:-/run/user/10000} WAYLAND_DISPLAY=${WL:-wayland-0}
sudo dmesg -c > /dev/null
while [ -s "$rem" ]; do
  ./deqp-vk --deqp-caselist-file="$rem" --deqp-log-images=disable --deqp-log-shader-sources=disable \
    --deqp-log-filename="$N.qpa" --deqp-watchdog=enable > "$N.out" 2>&1 &
  P=$!; hot=0
  while kill -0 $P 2>/dev/null; do
    if [ "$(cat /sys/class/thermal/thermal_zone3/temp)" -ge 60000 ] && [ $hot = 0 ]; then kill -TERM $P; hot=1; fi
    sleep 1
  done
  wait $P; rc=$?
  awk -v R="$R" -v L="$N.last" 'BEGIN{p=0}
    /^Test case \047/ {split($0,a,"\047"); n=a[2]; p=1; next}
    p && /^  (Pass|Fail|NotSupported|QualityWarning|CompatibilityWarning|InternalError|ResourceError|Timeout|Crash|DeviceLost)[ (]/ {
      s=$1; sub(/^  [A-Za-z]+ ?/,""); print n, s, $0 >> R; p=0}
    END{ if (p) print n > L; else printf "" > L }' "$N.out"
  last=$(cat "$N.last")
  if sudo dmesg | grep -v 'Modules linked' | grep -qiE 'panfrost.*(fault|timeout)|Unhandled Page fault'; then
    [ -n "$last" ] && echo "$last GPUFault rc=$rc" >> "$R"
    sudo dmesg | grep -v 'Modules linked' | grep -iE 'panfrost|fault' | head -20 > "$N.dmesg"
    echo "STOP: GPU fault, see $N.dmesg"; exit 3
  fi
  if [ -z "$last" ]; then
    # DeviceLost aborts the run without a crash: drop what has a result and go on with the rest.
    grep -q 'Test run was ABORTED' "$N.out" || break
    echo "aborted after $(tail -1 "$R" | cut -d' ' -f1-2)"
    awk -v R="$R" 'FILENAME == R { done[$1] = 1; next } !done[$0]' "$R" "$rem" > "$rem.n" && mv "$rem.n" "$rem"
    continue
  fi
  if [ $hot = 1 ]; then
    echo "thermal pause at $last"
    while [ "$(cat /sys/class/thermal/thermal_zone3/temp)" -ge 45000 ]; do sleep 5; done
    awk -v R="$R" 'FILENAME == R { done[$1] = 1; next } !done[$0]' "$R" "$rem" > "$rem.n" && mv "$rem.n" "$rem"
  else
    echo "$last Crash rc=$rc $(tail -3 "$N.out" | tr '\n' ' ')" >> "$R"
    # deqp runs in its own tree order, not list order: drop every test with a result (incl. the crashed one).
    awk -v R="$R" 'FILENAME == R { done[$1] = 1; next } !done[$0]' "$R" "$rem" > "$rem.n" && mv "$rem.n" "$rem"
  fi
done
awk '{print $2}' "$R" | sort | uniq -c
