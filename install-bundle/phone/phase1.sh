# phone/phase1.sh: device package + firmware + kernel r22 apk on the bare rootfs (needs Wi-Fi: pulls ~43 repo packages).
. /tmp/t2s-bundle/phone/lib.sh
ls /tmp/pkgs/device-samsung-t2s-16-r1.apk >/dev/null || die "/tmp/pkgs not pushed"
apk update >/dev/null || die "apk update failed: no internet on the phone? connect Wi-Fi first (install.sh wifi)"
sync
apk add --allow-untrusted /tmp/pkgs/device-samsung-t2s-16-r1.apk /tmp/pkgs/device-samsung-t2s-nonfree-firmware-16-r1.apk \
	/tmp/pkgs/firmware-samsung-t2s-3-r0.apk /tmp/pkgs/linux-samsung-p3s-5.4.302-r22.apk
sync
# postmarketos-base-downstream-dropbear swaps OpenSSH for dropbear: keep OpenSSH
rc-update del dropbear default >/dev/null 2>&1 || true
rc_on sshd
no_usb_signaller
# audio stays OFF until phase7 (the service would boot the ABOX DSP)
sed -i 's/^T2S_AUDIO=.*/T2S_AUDIO=no/' /etc/conf.d/t2s-audio
sync
apk list -I 2>/dev/null | grep -E '^(device-samsung-t2s|firmware-samsung-t2s|linux-samsung-p3s)-' || true
rc-update show default | grep -E 'sshd|dropbear|usb-signaller|t2s-' || true
grep T2S_AUDIO= /etc/conf.d/t2s-audio
say "phase1 done. Reboot (you): ssh user@172.16.42.1 'sync; sudo reboot'"
say "after the reboot: Wi-Fi loads from /lib/modules now; reconnect if needed with nmcli --ask"
