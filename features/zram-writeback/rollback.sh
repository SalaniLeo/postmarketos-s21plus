#!/bin/bash
# Stops zram writeback (swap comes back into RAM first: run with little swap in use), disables it and goes back to
# the plain postmarketOS zram. The ext4 on SUPER and its files are left in place.
set -eu
here=$(cd "$(dirname "$0")" && pwd); . "$here/../_lib/t2s-deploy.sh"
t2s_guard
t2s_confirm "stop and disable t2s-zram-wb, restart postmarketos-zram-swap"
t2s_exec 'rc-service t2s-zram-wb stop; rc-update del t2s-zram-wb default; rc-service postmarketos-zram-swap restart; cat /proc/swaps'
t2s_rollback zram-writeback
