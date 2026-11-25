#!/bin/bash
# Installs zram writeback to the SUPER partition (t2s-zram-wb service + t2s-zram-wbd daemon).
# The partition must already be formatted (DESTRUCTIVE, once, by hand; SUPER holds no Android on this phone):
#   ssh user@172.16.42.1 'sudo mkfs.ext4 -q -F -L t2s-zramwb -m 0 /dev/disk/by-partlabel/super'
set -eu
here=$(cd "$(dirname "$0")" && pwd); . "$here/../_lib/t2s-deploy.sh"
t2s_guard
t2s_exec '[ "$(blkid -s LABEL -o value "$(readlink -f /dev/disk/by-partlabel/super)")" = t2s-zramwb ] || { echo "SUPER is not formatted as t2s-zramwb: see the mkfs line at the top of deploy.sh" >&2; exit 1; }'
t2s_confirm "install t2s-zram-wb (zram writeback + 5 GB swapfile on SUPER), enable it at boot and start it now"
t2s_push zram-writeback "$here/t2s-zram-wb.initd" /etc/init.d/t2s-zram-wb 755
t2s_push zram-writeback "$here/t2s-zram-wbd" /usr/local/sbin/t2s-zram-wbd 755
t2s_exec 'sync; rc-update add t2s-zram-wb default; rc-service t2s-zram-wb restart; cat /proc/swaps'
