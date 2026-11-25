# r7 - v0 baseline: pristine pmaports linux-samsung-p3s

- Status: GOOD (baseline; first kernel built from the unmodified pmaports recipe)
- Built: 2026-11-13 10:57 UTC
- Base: Proton a0d73239 (5.4.302-ProtonPlus-v6.1.0)
- Patches: statx-add-mount-id, statx-add-mount-root, faccessat2 (userspace-compat only)
- Config: upstream `config-samsung-p3s.aarch64` unchanged
- Camera, sensorhub, vision, ea8082 panel, Mali bv_r38p0 Makefiles blanked by the recipe (`# disabled for pmOS`)
- Modules: 259, vmlinuz sha256 0178c528b224
- Files here: upstream APKBUILD/config/patches, r7 apk
- Use: the clean start for rebuilding the kernel from zero, adding one patch per version.

## Test images (generated, not flashed)
`images/boot.img` + `images/vendor_boot.img`, built from the r7 apk on the stock vendor_boot via `features/camera-main/make-test-images.sh` (moved to archive/not-working-2026-11-16/features/camera-main/; current tool: kernels/tools/make-images.sh).
sha256: boot 95816d1fd51d, vendor_boot 174b35051b6c.
Expect: boots, USB RNDIS (ssh user@172.16.42.1) only. No display driver (t2s-drm-decon not in r7), no Panfrost, no audio fixes.
Flash (user, phone in download mode): `heimdall flash --BOOT boot.img --VENDOR_BOOT vendor_boot.img` - nothing else.
Result of the stock-based pair: did not boot (splash, no USB).

## Correction (2026-11-16)
The first test images above (stock vendor_boot + r7 modules) are not the right pair; also `images/boot.img` (5.4.302-postmarketos-t2s, linux-samsung-t2s r0) was never shown to boot (the Nov 13 `usb-events.log` shows stock recovery, not pmOS).
The matched r7 pair is what pmbootstrap generated when the rootfs was installed (chroot_rootfs_samsung-t2s/boot, 2026-11-13 12:17): `pmbootstrap-images/boot.img` (kernel #8 = r7) + `vendor_boot.img` (13.9 MB initramfs, vs 24 MB in the stock-based one).
Result of pmbootstrap pair (boot.img + vendor_boot.img only, rootfs left as flashed): BOOTS, USB gadget 18d1:d001 up, sshd answers (2026-11-16). Reference known-good v0.
Flash: `sudo heimdall flash --BOOT boot.img --VENDOR_BOOT vendor_boot.img`
