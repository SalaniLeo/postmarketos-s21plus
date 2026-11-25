# phone: memm.sh -> Steam PSS+SwapPSS (MB), Shmem, Unevictable, MemAvailable
t=0; for p in $(pgrep -x steam) $(pgrep -x steamwebhelper); do
  v=$(awk '/^Pss:|^SwapPss:/{s+=$2} END{print s+0}' /proc/$p/smaps_rollup 2>/dev/null); t=$((t+${v:-0})); done
echo "steam=$((t/1024))M nproc=$(pgrep -x steamwebhelper | wc -l) $(awk '/^(Shmem|Unevictable|MemAvailable):/{printf "%s%dM ", $1, $2/1024}' /proc/meminfo)"
