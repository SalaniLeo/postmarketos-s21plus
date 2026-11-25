# r18 - r17 kernel + device tree with simple-framebuffer

- Status: GOOD (see test result below; was UNTESTED when created)
- Parent: r17 (same boot.img byte for byte; same kernel apk). Only vendor_boot changes: dtb replaced by `exynos2100-t2s.dtb` from the device package (391168 B), which adds `framebuffer@fa000000` (simple-framebuffer, 1080x2400 a8r8g8b8) to the old DTB (390224 B). No other DT difference.
- Why: r17 test 2 (2026-11-16): staged module load works up to `dpu`; `dpu` itself (not t2s_drm) freezes the phone at decon fb allocation (`want 20738048 bytes for window[13]`, log ops/reports/k17-staged-load.log). The device package's design keeps fbcon on simple-framebuffer while dpu loads (t2s-display.initd / modules-initfs comments); the r7 DTB has no such node.
- Images: images/boot.img 80fb0a22ff69 (= r17), images/vendor_boot.img 1c1bc750a9dd.
- Test (nothing autoloads: modules are NOT put in /lib/modules): push modules to /tmp/m, depmod -b, then `modprobe -d /tmp/m -S 5.4.302-ProtonPlus-v6.1.0` in order: s2mpb02_regulator s2dos05_regulator mcd_panel_s6e3fab dp_ext_func hdcp2 dpu, then t2s_drm.
- Recovery: re-flash r17 or r07/pmbootstrap-images (kernel-only flash; rootfs survives).

## Test (2026-11-16 ~03:30)
- Flashed by the user (kernel-only): phone BOOTS, USB gadget up, sshd answers. Display modules not yet loaded.
- ssh key/sudo were lost (unsynced writes before a forced reboot). Display staged-load test = first task of next session, see ../HANDOFF.md.

## Test result (2026-11-16 11:36) - GOOD
- Staged manual load from /tmp/m (nothing in /lib/modules): s2mpb02_regulator, s2dos05_regulator, mcd_panel_s6e3fab, dp_ext_func, hdcp2, dpu, t2s_drm: ALL load, no freeze.
- `/dev/dri/card0` present; dmesg: `t2s_drm: decon fb 1080x2400 ... [drm] Initialized t2s_drm 1.2.0 ... 1080x2400 panel ready (card0)`, mode 1080x2400@120. Log: ops/reports/k18-load.log.
- Root cause of the r17 `dpu` freeze: the DTB lacked the `simple-framebuffer` node (framebuffer@fa000000). With it, dpu probes fine. Not a kernel bug.
- Status: GOOD. Panel picture CONFIRMED by the user (colour bars via tools/drm-bars.py, 2026-11-16 ~11:50). Note: fbdev (/dev/fb1) is unwritable once t2s_drm is loaded (ENODEV): draw via DRM.
