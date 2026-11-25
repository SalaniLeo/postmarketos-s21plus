#!/bin/sh
# Usage (phone host): ctsgrp.sh PREFIX OUTNAME PATTERN...   runs deqp-vk groups in the Debian chroot
P=$1; N=$2; shift 2
O=/home/user/steam-exp/debian/home/user/d3d11-build/cts/$N; mkdir -p $O
sudo dmesg -c >/dev/null
for pat in "$@"; do
  tag=$(echo "$pat" | tr -c 'a-zA-Z0-9_\n' _)
  cd /home/user/steam-exp
  timeout 1500 ./enter.sh sh -c "cd ~/d3d11-build/cts && VK_ICD_FILENAMES=/home/user/d3d11-build/$P/icd.json PANVK_DEBUG= LD_LIBRARY_PATH=\$PWD/lib ./deqp-vk --deqp-case='$pat' --deqp-log-images=disable --deqp-log-shader-sources=disable --deqp-log-filename=/dev/null --deqp-watchdog=enable > $N/$tag.out 2>&1"
  rc=$?
  echo "$pat rc=$rc $(grep -E '^ +(Passed|Failed|Not supported|Warnings|Waived):' $O/$tag.out | tr -s ' ' | tr '\n' ' ')"
  grep -B1 -E '^  (Fail|Crash|InternalError|ResourceError|Timeout|DeviceLost)' $O/$tag.out | grep "^Test case" | head -5
  if sudo dmesg | grep -qiE 'panfrost.*(fault|timeout)|Unhandled Page fault'; then sudo dmesg | grep -iE 'panfrost|fault' | head -8; echo STOP-GPU-FAULT; exit 3; fi
  echo "G3D=$(cat /sys/class/thermal/thermal_zone3/temp)"
done
