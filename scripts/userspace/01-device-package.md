# Userspace step 1: device package + firmware + kernel package on the bare rootfs (2026-11-16)

Series: [01 device](01-device-package.md) | [02 GNOME/GDM](02-gnome-gdm.md) ([.sh](02-gnome-gdm.sh), [03 fixes](03-gnome-fixes.sh)) | [04 sensors](04-sensors.md) | [05 light/Flatpak](05-light-flatpak.md) | [06 audio](06-audio-silent.md) | [07 quick settings](07-quick-settings.md). Automated, with all fixes: [install-bundle](../../install-bundle/README.md) (`install.sh wifi, phase1`).

Prereq: kernel pair r22 flashed (kernels/r22), ssh key + sudo set up (kernels/README.md "After flashing a rootfs"),
phone on Wi-Fi (modprobe -d /tmp/m ... dhd_bcm4375; `sudo nmcli device wifi connect "<ssid>" --ask`, user types the password).

```
P=~/.local/var/pmbootstrap/packages/edge/aarch64
ssh user@172.16.42.1 'mkdir -p /tmp/pkgs'
# (as done on 2026-11-16 first: 16-r0 + firmware 2-r0; SUPERSEDED: use packages-built/device-samsung-t2s-16-r1.apk,
#  packages-built/device-samsung-t2s-nonfree-firmware-16-r1.apk, packages-built/firmware-samsung-t2s-3-r0.apk, as the bundle does)
for f in $P/device-samsung-t2s-16-r0.apk $P/device-samsung-t2s-nonfree-firmware-16-r0.apk $P/firmware-samsung-t2s-2-r0.apk kernels/r22/linux-samsung-p3s-5.4.302-r22.apk; do
  ssh user@172.16.42.1 "cat > /tmp/pkgs/$(basename $f)" < $f; done
ssh user@172.16.42.1 'sync; sudo apk add --allow-untrusted /tmp/pkgs/*.apk'   # ~1 min, pulls 43 packages from the repos
```
Fix-ups right after (the post-install scripts do these things):
- `sudo rc-update del dropbear default; sudo rc-update add sshd default` (postmarketos-base-downstream-dropbear swaps OpenSSH for dropbear)
- `sudo sed -i 's/^T2S_AUDIO=.*/T2S_AUDIO=no/' /etc/conf.d/t2s-audio` (audio off until step 06; the service otherwise brings up the ABOX DSP)
- `sudo rc-update del usb-signaller default` (it kills USB networking; comes back after apk installs)
- `sync`, then reboot and watch (a bootloop means: reflash rootfs, see kernels/README.md).
Installed services (default runlevel): t2s-display, t2s-touch, t2s-bluetooth, bluetooth, t2s-batlimit, t2s-audio (off), t2s-screenshot. t2s-drm/t2s-gpu only when gdm/t2s-dm exists.
Modprobe config: /etc/modprobe.d/samsung-t2s-blacklist.conf blacklists dpu etc. so udev does not load the display stack out of order.
