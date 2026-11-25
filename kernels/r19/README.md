# r19 - Wi-Fi + Bluetooth group

- Status: GOOD
- Built: 2026-11-16 ~11:57 UTC, parent r18. Log: ../../ops/reports/k19-build.log
- Changes: `cfg80211-reg-null-regdom.patch`, `bt-restore-hci-sock.patch`; `CONFIG_PID_NS=y`.
- Patches total: statx x2, faccessat2, t2s-drm-decon, cfg80211-reg-null-regdom, bt-restore-hci-sock.
- DTB: r18's (simple-framebuffer). Images: images/boot.img, images/vendor_boot.img (see SHA256SUMS).
- Test: flash kernel-only; boots? then staged display load as in r18 (must still work); then Wi-Fi/BT modules load from /tmp (NOT /lib/modules): dhd_bcm4375 and BT modules, check scan.
- Recovery: re-flash r18 (`kernels/r18/images`).

## Test result (2026-11-16 12:00-12:10) - GOOD
- Flashed kernel-only: boots (#20), key/sudo survived (synced before flash).
- Staged display load (from /tmp/m): still works, card0, panel ready (log ops/reports/k19-load.log).
- Wi-Fi: firmware copied from firmware-samsung-t2s-2-r0.apk into /lib/firmware (inert); `modprobe -d /tmp/m dhd_bcm4375` -> wlan0 + swlan0 appear, scan via temp wpa_supplicant found 20 networks (2.4 + 5 GHz). Not connected to any network. Log: ops/reports/k19-wifi.log.
- Bluetooth: rfkill `bcm43xx` powers on; AF_BLUETOOTH HCI raw socket opens (the bt-restore-hci-sock patch works). hci0 not created: `btattach` (bluez) is not installed on this bare rootfs; attach (`btattach -B /dev/ttySAC1 -P bcm -S 115200`) needs bluez, do it with the userspace install.
