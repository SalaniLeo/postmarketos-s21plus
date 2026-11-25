#!/bin/sh
# Game FPS + GPU busy sampler (phone, needs sudo + perf). No screenshots, no input.
# Usage: gamebench.sh LABEL [SECONDS]   -> /home/user/gamebench/LABEL/{summary.txt,fence.data}
# FPS = xcb_present_pixmap calls (uprobe on the chroot's libxcb-present, used by Mesa X11 WSI).
# GPU busy = panfrost dma_fence init..signaled per slot (tools/gpu-busy.py logic).
L=$1; S=${2:-20}; O=/home/user/gamebench/$L; mkdir -p $O
# Proton here runs without the runtime container, so the chroot's own libxcb-present is used.
LIB=/home/user/steam-exp/debian/usr/lib/aarch64-linux-gnu/libxcb-present.so.0.0.0
sudo perf probe -q -d 'probe_libxcb:*' 2>/dev/null
sudo perf probe -q -x "$LIB" xcb_present_pixmap || exit 1
tz() { for z in /sys/class/thermal/thermal_zone*; do [ "$(cat $z/type)" = "$1" ] && cat $z/temp; done; }
G=/sys/class/devfreq/18500000.mali
echo "start G3D=$(tz G3D) BIG=$(tz BIG) gpufreq=$(cat $G/cur_freq)" > $O/summary.txt
( i=0; while [ $i -lt $S ]; do cat $G/cur_freq; sleep 1; i=$((i+1)); done ) > $O/freq.txt &
sudo perf record -q -a -o $O/fence.data -e dma_fence:dma_fence_init -e dma_fence:dma_fence_signaled -e probe_libxcb:xcb_present_pixmap -- sleep $S 2>/dev/null
wait

sudo perf probe -q -d 'probe_libxcb:*'
sudo perf script -f -i $O/fence.data 2>/dev/null > $O/fence.txt
echo "end G3D=$(tz G3D) BIG=$(tz BIG)" >> $O/summary.txt
awk '{s+=$1;n++} END{printf "gpufreq avg %.0f MHz\n", s/n/1e6}' $O/freq.txt >> $O/summary.txt
grep xcb_present_pixmap $O/fence.txt | awk -v S=$S '{c[$1]++} END{for(k in c) printf "present %s: %d frames, %.2f fps\n", k, c[k], c[k]/S}' >> $O/summary.txt
python3 /home/user/gamebench/gpu-busy.py < $O/fence.txt >> $O/summary.txt
rm -f $O/fence.txt
cat $O/summary.txt
sudo chown user $O/fence.data
