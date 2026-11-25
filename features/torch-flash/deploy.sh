#!/bin/bash
# Installs the t2s-torch helper only. Loading the LED module is a manual step with the user present (see README).
set -eu
here=$(cd "$(dirname "$0")" && pwd); . "$here/../_lib/t2s-deploy.sh"
t2s_guard
t2s_confirm "install /usr/bin/t2s-torch and an app-grid entry (does NOT load any kernel module)"
t2s_push torch-flash "$here/t2s-torch" /usr/bin/t2s-torch 755
t2s_push torch-flash "$here/t2s-torch.desktop" /usr/share/applications/t2s-torch.desktop 644
echo "Next, user present:  sudo modprobe leds-s2mpb02 ; dmesg | tail ; ls /sys/class/camera/flash ; t2s-torch on 60 -t 20"
