# phone: ab.sh LABEL LIB  -> installs LIB in Debian, waits for G3D<50/BIG<55 C, starts DRG, waits until the game
# thread used 120 s CPU (+30 s), benchmarks 20 s (DRG main menu)
L=$1; LIB=$2
P=$(pgrep -x FSD-Win64-Shipp); [ -n "$P" ] && kill -TERM $P
for i in $(seq 40); do pgrep -x FSD-Win64-Shipp >/dev/null || break; sleep 1; done
cd /home/user/gamebench; H=$(sha256sum $LIB | cut -d" " -f1)
sudo python3 install-debian-driver.py $LIB $H > /dev/null; sync
sha256sum /home/user/steam-exp/debian/usr/local/lib/t2s-vulkan/libvulkan_panfrost.so | cut -c1-16
tz() { for z in /sys/class/thermal/thermal_zone*; do [ "$(cat $z/type)" = "$1" ] && cat $z/temp; done; }
while [ "$(tz G3D)" -ge 50000 ] || [ "$(tz BIG)" -ge 55000 ]; do sleep 10; done
echo "cool at $(date +%T) G3D=$(tz G3D) BIG=$(tz BIG)"
cd /home/user/steam-exp; ./enter.sh sh -c "~/run-steam.sh -applaunch 548430" >/dev/null 2>&1 &
for i in $(seq 120); do pgrep -x FSD-Win64-Shipp >/dev/null && break; sleep 5; done
P=$(pgrep -x FSD-Win64-Shipp)
for i in $(seq 120); do [ "$(awk '{print $14}' /proc/$P/stat)" -gt 12000 ] && break; sleep 5; done
sleep 30
/home/user/gamebench/gamebench.sh $L 20 | grep -E "fps|busy|freq"
sudo perf script -f -i /home/user/gamebench/$L/fence.data 2>/dev/null | python3 /home/user/gamebench/union.py
rm -f /home/user/gamebench/$L/fence.data
