#!/bin/sh
# memlog.sh LOG [INTERVAL]: RAM / zram / swap / pinned-memory samples, synced each line (survives a hard reset)
LOG=${1:-/home/user/zramwb-memlog.txt}; IV=${2:-5}
while :; do
  m=$(awk '/^(MemAvailable|MemFree|Shmem|Unevictable|Mlocked|SwapFree):/{printf "%s=%dM ", $1, $2/1024}' /proc/meminfo)
  z=$(awk '{printf "zorig=%dM zcomp=%dM zram_ram=%dM", $1/1048576, $2/1048576, $3/1048576}' /sys/block/zram0/mm_stat)
  b=$(awk '{printf "wb=%dM", $2*4/1024}' /sys/block/zram0/bd_stat)
  s=$(awk 'NR>1{printf "%s=%dM ", $1, $4/1024}' /proc/swaps | sed 's#/var/lib/t2s-zramwb/##; s#/dev/##g')
  p=$(cat /proc/pressure/memory | awk '/full/{print "psi_full10=" $2}' | sed 's/avg10=//')
  t=$(for zz in /sys/class/thermal/thermal_zone*; do [ "$(cat $zz/type)" = G3D ] && echo $(( $(cat $zz/temp) / 1000 )); done)
  g=$(pgrep -x Cyberpunk2077.e >/dev/null && echo cp=up || echo cp=-)
  echo "$(date +%T) $m$z $b $s$p G3D=${t}C $g" >> "$LOG"; sync "$LOG" 2>/dev/null || sync
  sleep "$IV"
done
