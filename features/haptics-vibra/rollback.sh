#!/bin/bash
set -eu
here=$(cd "$(dirname "$0")" && pwd); . "$here/../_lib/t2s-deploy.sh"
t2s_guard
t2s_exec 'rc-service t2s-vibra stop 2>/dev/null; rc-update del t2s-vibra default 2>/dev/null; rm -f /usr/libexec/t2s-vibrad /usr/local/src/t2s-vibrad.c; true'
t2s_rollback haptics-vibra
t2s_exec 'udevadm control --reload; echo rolled back (firmware files removed; the driver keeps whatever it loaded until the next reboot)'
