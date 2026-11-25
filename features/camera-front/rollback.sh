#!/bin/sh
# Laptop: remove the persistent front camera. The loaded modules stay until the next reboot (cannot be unloaded).
set -e
H=${T2S_HOST:-user@172.16.42.1}
ssh "$H" 'sudo sh -s' <<'REMOTE'
set -e
rc-service t2s-camd stop 2>/dev/null || true
rc-update del t2s-camd default 2>/dev/null || true
rc-update del t2s-camera default 2>/dev/null || true
rm -f /etc/init.d/t2s-camd /etc/conf.d/t2s-camd /etc/init.d/t2s-camera /etc/conf.d/t2s-camera
rm -f /etc/udev/rules.d/60-persistent-v4l.rules /etc/udev/rules.d/99-t2s-exynos-is-lock.rules
rm -f /etc/wireplumber/wireplumber.conf.d/51-t2s-hide-raw-camera-nodes.conf
[ -f /var/lib/t2s-features/camera-fw.files ] && xargs rm -f < /var/lib/t2s-features/camera-fw.files && rm -f /var/lib/t2s-features/camera-fw.files
rm -rf /usr/lib/t2s-camera /var/lib/t2s-camera
udevadm control --reload
sync
echo "camera removed; reboot to unload the camera modules"
REMOTE
