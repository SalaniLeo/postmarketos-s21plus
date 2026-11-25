# r17 - r7 + display driver (t2s-drm-decon) only

- Status: boots; `dpu` froze at decon fb allocation (DTB lacked simple-framebuffer; fixed in r18). Superseded.
- Built: 2026-11-16 02:31 UTC, parent r7. Log: ../../ops/reports/k17-build.log
- Base: Proton a0d73239 (5.4.302-ProtonPlus-v6.1.0)
- Change (one thing): `t2s-drm-decon.patch` (DRM driver t2s_drm for the DPU30/DECON, module) + `CONFIG_DRM_T2S_DECON=m`.
- Patches: statx-add-mount-id, statx-add-mount-root, faccessat2, t2s-drm-decon. Camera/sensorhub/vision Makefiles blanked as in r7.
- Config: r7 config + `CONFIG_DRM_T2S_DECON=m`. Modules: 260. Module `t2s_drm.ko` is NOT in the initramfs; load it from the rootfs after boot (`modprobe t2s_drm`).
- Images (`images/`): boot.img 80fb0a22ff69, vendor_boot.img cdacf55d039a. Made by `tools/make-images.sh` from the r7 pmbootstrap vendor_boot: only the 224 modules already in the ramdisk are swapped for r17's copies; cmdline, dtb, init unchanged.
- Test plan: flash boot+vendor_boot; ssh up? push `/lib/modules/5.4.302-ProtonPlus-v6.1.0` from the apk; `modprobe t2s_drm`; check `/dev/dri/card0` and the panel.
- Recovery: re-flash r07/pmbootstrap-images.
- Note: the patch copies in `pmaports/current/` had a "no longer up to date" header added, which breaks the recipe checksums; the files here are the originals (match the APKBUILD sums).

## Test 1 (2026-11-16)
- Flashed: boots (#18, ssh up). Kernel OK.
- `modprobe t2s_drm` alone -> phone hard-freezes after `exynos-decon 19f00000.decon_0: want 20738048 bytes for window[13]` (log: ops/reports/k17-t2s_drm-load.log). Needed a forced reboot.
- Cause (rootfs ordering, not kernel): the device package loads the display stack first (`modprobe -a s2mpb02_regulator s2dos05_regulator mcd_panel_s6e3fab dpu`, see t2s-display.initd) and only then t2s_drm. t2s_drm pulls `dpu` as a dependency without regulators/panel.
- Next: after reboot, load in that order and check /dev/dri/card0.

## Test 2 (2026-11-16)
- Fresh rootfs + r17 pair: boots. Modules staged in /tmp/m (not /lib/modules) after an earlier attempt that put them in /lib/modules caused a bootloop (udev autoload).
- Stage A (s2mpb02_regulator, s2dos05_regulator, mcd_panel_s6e3fab) and B (dp_ext_func, hdcp2): OK.
- `dpu` -> phone freezes (decon fb allocation, same spot as test 1). t2s_drm not reached. Result: r17 display = BAD without the simple-framebuffer DT node; see r18.

- 2026-11-16: images/ and the apk were moved to archive/not-working-2026-11-16/kernels/r17/ (never deleted).
