#!/bin/sh
# Start a headless mutter (Panfrost GL, virtual 1080x2400@120 monitor) as Wayland display wayland-t2s in /tmp/t2s-run on the phone
# (not /run/user/10000: elogind removes that when the last ssh session ends),
# for GPU tests when nobody is logged in. Use with WL=wayland-t2s RUNDIR=/tmp/t2s-run guarded-run.sh/soak.sh. Stop: STOP=1 headless-session.sh
if [ "$STOP" = 1 ]; then ssh user@172.16.42.1 'pkill -TERM -u user -x mutter'; exit; fi
ssh user@172.16.42.1 'pgrep -u user -x mutter > /dev/null && exit 0; mkdir -p -m 700 /tmp/t2s-run; export XDG_RUNTIME_DIR=/tmp/t2s-run
nohup setsid dbus-run-session -- mutter --headless --wayland --no-x11 --wayland-display=wayland-t2s \
  --virtual-monitor 1080x2400@120 > /tmp/t2s-headless.log 2>&1 < /dev/null & sleep 5; ls /tmp/t2s-run/wayland-t2s'
