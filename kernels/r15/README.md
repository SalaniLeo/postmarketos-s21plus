# r15 - last known-good kernel before the camera attempt

- Status: GOOD (booted GNOME Mobile; Wi-Fi, BT, audio, touch, Panfrost, sensors worked on it)
- Built: 2026-11-14 16:08 UTC, from r14
- Base: Proton a0d73239
- Patches: r14 set (statx x2, faccessat2, bt-restore-hci-sock, t2s-drm-decon, panfrost-g78, cfg80211-reg-null-regdom) plus the audio/DRM/Panfrost-DVFS fixes added Nov 13-14 (abox-ctl-deadlock-fix, t2s-audio-dt-enable, unbound-prince-t2s, vts-mailbox-no-mask-read, panfrost-g78-dvfs, t2s-drm-swap-rb). The exact r15 list was not logged; the apk is the source of truth.
- Camera Makefile still blanked. Modules: 263, vmlinuz sha256 51c90434d798
- Files: linux-samsung-p3s-5.4.302-r15.apk
- No standalone boot.img/vendor_boot.img stored yet: generate with (moved to archive/not-working-2026-11-16/features/camera-main/; current tool: kernels/tools/make-images.sh) `features/camera-main/make-test-images.sh <apk> images/vendor_boot.img <outdir>` (needs unpack_bootimg/mkbootimg).
- Recovery: build images from this apk and flash boot + vendor_boot via heimdall.
