#!/bin/sh
# Unmount everything under the chroot (run before removing it).
R=/home/user/steam-exp/debian
grep " $R" /proc/mounts | awk '{print $2}' | sort -r | while read m; do sudo umount -l "$m"; done
grep " $R" /proc/mounts || echo "no mounts left"
