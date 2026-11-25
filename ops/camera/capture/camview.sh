#!/bin/sh
# Phone, as user: live front-camera preview. Needs load-camera.sh done and /tmp/cam/iscap built.
# camview.sh [secs] [analog_gain]   (window close or secs -> clean stream off)
SECS=${1:-120}
GAIN=${2:-8000}
pid=$(pgrep -u "$(id -u)" -x gnome-shell | head -1)
[ -n "$pid" ] && eval "$(tr '\0' '\n' < /proc/$pid/environ | grep -E '^(WAYLAND_DISPLAY|DISPLAY|XDG_RUNTIME_DIR|DBUS_SESSION_BUS_ADDRESS)=' | sed 's/^/export /')"
sudo rm -f /dev/shm/t2s-cam.rgb
sudo sh -c "/tmp/cam/iscap -a 0,0 -d 1 -p 1 -W 3648 -H 2736 -x 7 -S 7 -E -1 -G $GAIN,1000 -P $SECS > /tmp/cam/logs/preview.out 2>&1 & echo \$! > /tmp/cam/preview.pid"
python3 /tmp/cam/camview.py &
vpid=$!
while kill -0 $vpid 2>/dev/null && sudo kill -0 "$(cat /tmp/cam/preview.pid)" 2>/dev/null; do sleep 1; done
sudo kill -INT "$(cat /tmp/cam/preview.pid)" 2>/dev/null
kill $vpid 2>/dev/null
sleep 2
tail -4 /tmp/cam/logs/preview.out
