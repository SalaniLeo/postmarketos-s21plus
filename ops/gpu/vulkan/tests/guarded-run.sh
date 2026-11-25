#!/bin/sh
# Run a command on the phone with the dev ICD inside the Wayland session; stop it (SIGINT, then SIGTERM)
# after SECONDS, at the first GPU fault/timeout in dmesg, or as soon as the G3D sensor reaches the 60 C test guard
# (graphic-driver.md).
# Never SIGKILL: killing a GPU client with queued jobs that depend on faulted jobs deadlocked the 5.4 scheduler.
# A client still alive 30 s after the stop is left running and reported (STILL RUNNING).
# A non-interactive sh starts background jobs with SIGINT ignored (GTK apps then only died from the SIGKILL
# fallback), so SIGTERM follows 3 s after SIGINT; like SIGINT it does not stop the DRM scheduler entity (only an
# exit by SIGKILL does). Full kernel log of the run: /tmp/vk/dmesg.log on the phone.
# Usage: guarded-run.sh SECONDS COMMAND [ARGS...]
# WL=wayland-t2s RUNDIR=/tmp/t2s-run: use the headless compositor of headless-session.sh instead of the GNOME session (wayland-0).
T=$1; shift
ICD=${ICD:-/tmp/vk/dev/icd.json}
WL=${WL:-wayland-0}
RUNDIR=${RUNDIR:-/run/user/10000}
ssh user@172.16.42.1 "export XDG_RUNTIME_DIR=$RUNDIR WAYLAND_DISPLAY=$WL PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 VK_ICD_FILENAMES=$ICD
export DBUS_SESSION_BUS_ADDRESS=\$(tr '\\0' '\\n' < /proc/\$(pgrep -u user -x gnome-shell || pgrep -u user -nx mutter)/environ | sed -n 's/^DBUS_SESSION_BUS_ADDRESS=//p')
cd /tmp/vk; sudo dmesg -c >> /tmp/vk/dmesg-all.log
$* > /tmp/vk/guarded.log 2>&1 & P=\$!
max=0; stop=none; n=0
while kill -0 \$P 2>/dev/null; do
  t=\$(cat /sys/class/thermal/thermal_zone3/temp); [ \$t -gt \$max ] && max=\$t
  if [ \$t -ge 60000 ] && [ \$stop = none ]; then kill -INT \$P; stop=thermal; sn=\$n; fi
  if [ \$stop = none ] && sudo dmesg | grep -q -E 'Unhandled Page fault|gpu sched timeout|js fault'; then kill -INT \$P; stop=fault; sn=\$n; fi
  n=\$((n + 1)); if [ \$n -gt $T ] && [ \$stop = none ]; then kill -INT \$P; stop=time; sn=\$n; fi
  if [ \$stop != none ] && [ \$n -eq \$(( \$sn + 3 )) ]; then kill -TERM \$P; fi
  if [ \$stop != none ] && [ \$n -gt \$(( \$sn + 30 )) ]; then echo STILL RUNNING \$P; break; fi
  sleep 1
done
kill -0 \$P 2>/dev/null && rc=running || { wait \$P; rc=\$?; }
grep -v 'WARNING: panvk' /tmp/vk/guarded.log | tail -40
echo \"rc=\$rc max_G3D=\$max stop=\$stop\"
sudo dmesg > /tmp/vk/dmesg.log; grep -v 'Modules linked in' /tmp/vk/dmesg.log | grep -i -E 'panfrost|fault|WARNING' | head -5"
