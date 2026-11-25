# phone: uibench.sh -> GPU busy per slot (5 s) + gamescope composite rate (8 s strace)
cd /tmp && timeout 20 sudo -n perf record -q -a -e dma_fence:dma_fence_init -e dma_fence:dma_fence_signaled -o /tmp/gb.data sleep 5 2>/dev/null
sudo -n perf script -f -i /tmp/gb.data 2>/dev/null | python3 /home/user/gamebench/gpu-busy.py | tail -2; sudo rm -f /tmp/gb.data
G=$(pgrep -x gamescope-wl | head -1)
timeout 8 strace -f -T -e trace=ioctl -p $G -o /tmp/gs.st 2>/dev/null
echo "gamescope fps=$(( $(grep -c PANFROST_SUBMIT /tmp/gs.st) / 8 )) waits(ms): $(grep SYNCOBJ_WAIT /tmp/gs.st | grep -oE '<[0-9.]+>' | tr -d '<>' | awk '{s+=$1;n++} END{if(n) printf "%.1f avg", s/n*1000}')"
rm -f /tmp/gs.st
