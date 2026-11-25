#!/bin/bash
set -eu
here=$(cd "$(dirname "$0")" && pwd); . "$here/../_lib/t2s-deploy.sh"
t2s_guard
t2s_exec '[ -x /usr/bin/t2s-torch ] && /usr/bin/t2s-torch off; true'
t2s_rollback torch-flash
echo "if you loaded the module: sudo modprobe -r leds-s2mpb02 (or just reboot)"
