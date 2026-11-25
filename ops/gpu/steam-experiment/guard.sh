#!/bin/sh
# Run a command, log G3D/BIG temps and free RAM every 5 s to guard.log,
# SIGTERM the whole chroot user session (uid 10000 processes under the chroot) at G3D >= $MAXT C (default 82, kernel throttles G3D at 88) or after $LIMIT s.
# MINFREE=N (MiB, default 0 = off): also stop when MemAvailable + SwapFree drops below N
# (a game filled RAM + zram swap and the phone rebooted, 2026-11-23).
# Usage: LIMIT=600 guard.sh ./enter.sh cmd ...
LIMIT=${LIMIT:-600}
MAXT=${MAXT:-82}
MINFREE=${MINFREE:-0}
LOG=${LOG:-/home/user/steam-exp/guard.log}
tz() { for z in /sys/class/thermal/thermal_zone*; do [ "$(cat $z/type)" = "$1" ] && cat $z/temp; done; }
R=/home/user/steam-exp/debian
chrootpids() { for p in /proc/[0-9]*; do [ "$(readlink $p/root 2>/dev/null)" = "$R" ] && echo ${p#/proc/}; done; }
"$@" &
PID=$!
T=0
while kill -0 $PID 2>/dev/null; do
  g=$(tz G3D); b=$(tz BIG)
  a=$(awk '/MemAvailable/{print int($2/1024)}' /proc/meminfo); s=$(awk '/SwapFree/{print int($2/1024)}' /proc/meminfo)
  echo "$(date +%T) t=$T G3D=$g BIG=$b avail=${a}M swapfree=${s}M" >> "$LOG"
  if [ "$g" -ge $((MAXT*1000)) ] || [ $T -ge $LIMIT ] || [ $((a+s)) -lt $MINFREE ]; then
    echo "$(date +%T) stop: G3D=$g T=$T free=$((a+s))M" >> "$LOG"
    [ $((a+s)) -lt $MINFREE ] && notify-send -i dialog-warning "Steam stopped" "Memory nearly full ($((a+s)) MiB left)" 2>/dev/null
    [ "$g" -ge $((MAXT*1000)) ] && notify-send -i dialog-warning "Steam stopped" "GPU at $((g/1000)) C (limit $MAXT C)" 2>/dev/null
    sudo kill -TERM $(chrootpids) 2>/dev/null
    sleep 15
    sudo kill -INT $(chrootpids) 2>/dev/null
    break
  fi
  sleep 5; T=$((T+5))
done
wait $PID
