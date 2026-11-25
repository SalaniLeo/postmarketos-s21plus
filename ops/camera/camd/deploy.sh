#!/bin/sh
# Laptop: after ../load-camera.sh, push + build iscap and t2s-camd in /tmp/cam and start t2s-camd in the
# user's GNOME session. Apps then see "Front camera" and "Rear telephoto camera" PipeWire sources.
set -e
H=user@172.16.42.1
D=$(cd "$(dirname "$0")/.." && pwd)
ssh $H 'mkdir -p /tmp/cam/logs ~/.config/wireplumber/wireplumber.conf.d'
scp -q "$D/capture/iscap.c" "$D/camd/t2s-camd.c" $H:/tmp/cam/
scp -qr "$D/capture/meta" $H:/tmp/cam/
scp -q "$D/camd/51-t2s-hide-raw-camera-nodes.conf" $H:.config/wireplumber/wireplumber.conf.d/
ssh $H 'sh -s' <<'REMOTE'
set -e
cd /tmp/cam
gcc -O3 -march=armv8.2-a -Wall -Imeta -o iscap iscap.c -lm -lpthread
gcc -O2 -Wall -o t2s-camd t2s-camd.c $(pkg-config --cflags --libs libpipewire-0.3)
pid=$(pgrep -u "$(id -u)" -x gnome-shell | head -1)
eval "$(tr '\0' '\n' < /proc/$pid/environ | grep -E '^(XDG_RUNTIME_DIR|DBUS_SESSION_BUS_ADDRESS|WAYLAND_DISPLAY|DISPLAY)=' | sed 's/^/export /')"
# wireplumber must re-read the hide rule; load-camera.sh may also have stopped it
wp=$(pgrep -u "$(id -u)" -x wireplumber || true)
[ -n "$wp" ] && kill $wp && sleep 1
pgrep -u "$(id -u)" -x pipewire >/dev/null || { nohup pipewire > logs/pipewire.log 2>&1 & sleep 1; }
pgrep -u "$(id -u)" -x wireplumber >/dev/null || { nohup wireplumber > logs/wireplumber.log 2>&1 & sleep 2; }
pkill -u "$(id -u)" -x t2s-camd || true
sleep 1
nohup ./t2s-camd > logs/camd.log 2>&1 &
sleep 2
wpctl status 2>/dev/null | sed -n '/^Video/,/^Settings/p'
REMOTE
