#!/bin/sh
# Usage: cp-run.sh <label> <seconds> [extra env...]
L=$1; S=$2; shift 2
B=/home/user/steam-exp/debian/home/user/d3d12-build/$L
mkdir -p $B
export XDG_RUNTIME_DIR=/run/user/10000
amixer -c 0 cset "name=Left AMP Mute" Muted >/dev/null
amixer -c 0 cset "name=Right AMP Mute" Muted >/dev/null
M=$(pactl load-module module-null-sink sink_name=t2s_cp_$L)
echo "$M" > $B/null-sink-module
dmesg > $B/dmesg-before.txt
G="/home/user/.local/share/Steam/steamapps/common/Cyberpunk 2077/bin/x64/Cyberpunk2077.exe"
cd /home/user/steam-exp
export EXTRA_ENV="STEAM_COMPAT_DATA_PATH=/home/user/.local/share/Steam/steamapps/compatdata/1091500 STEAM_COMPAT_CLIENT_INSTALL_PATH=/home/user/.local/share/Steam SteamAppId=1091500 SteamGameId=1091500 PULSE_SERVER=unix:/run/user/10000/pulse/native PULSE_SINK=t2s_cp_$L VKD3D_LOG_FILE=/home/user/d3d12-build/$L/vkd3d.log PROTON_LOG=1 PROTON_LOG_DIR=/home/user/d3d12-build/$L $*"
timeout -s TERM $S sudo unshare -m --propagation private /usr/bin/env FAKE_AVAIL_MB="$FAKE_AVAIL_MB" EXTRA_ENV="$EXTRA_ENV" sh -c '
    R=/home/user/steam-exp/debian
    if [ -n "$FAKE_AVAIL_MB" ]; then
      mountpoint -q $R/proc || mount -t proc proc $R/proc
      awk -v a=$((FAKE_AVAIL_MB*1024)) "/^MemAvailable:/{printf \"MemAvailable:   %8d kB\\n\", a; next} {print}" /proc/meminfo > /tmp/t2s-fake-meminfo
      mount --bind /tmp/t2s-fake-meminfo $R/proc/meminfo
    fi
    exec env T2S_NS=1 EXTRA_ENV="$EXTRA_ENV" ./enter.sh "$@"' sh sh -c "cd \"\$(dirname \"$G\")\" && exec /home/user/box64-run.sh \"/home/user/.local/share/Steam/steamapps/common/Proton 11.0 (ARM64)/proton\" waitforexitandrun \"$G\" --skip-launcher" > $B/stdout.txt 2>&1
echo "rc=$?" > $B/rc
sleep 10
for p in $(pgrep -x GameThread); do grep -q Cyberpunk2077 /proc/$p/cmdline 2>/dev/null && kill -TERM $p; done
dmesg > $B/dmesg-after.txt
pactl unload-module $M
echo done >> $B/rc
