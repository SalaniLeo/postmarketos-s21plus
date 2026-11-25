# r20 - GPU group (Panfrost for Mali-G78)

- Status: GOOD
- Built: 2026-11-16 ~12:20 UTC, parent r19. Log: ../../ops/reports/k20-build.log
- Changes: `panfrost-g78.patch`, `panfrost-g78-dvfs.patch`, `panfrost-g78-dvfs-tmu-fix.patch`; `CONFIG_DRM_PANFROST=m`.
- History note: the DVFS/TMU patches were added after a GPU/TMU deadlock seen on the old line (see PHONE-RECAP: "GPU stability under sustained load").
- DTB: r18's. Images: images/ (see SHA256SUMS).
- Test: flash kernel-only; boots? staged display load still OK? then load panfrost from /tmp/m (NOT /lib/modules) and check /dev/dri/renderD128 and dmesg; no sustained load until userspace (mesa) is installed.
- Recovery: re-flash r19 (`kernels/r19/images`).

## Test result (2026-11-16 12:22) - GOOD (bring-up level)
- Flashed kernel-only: boots (#21); staged display load still OK (ops/reports/k20-load.log).
- `modprobe panfrost` alone does NOT bind: Samsung's mali_kbase (pulled in by dpu) owns 18500000.mali. Hand-over as in device pkg t2s-gpu.initd: first move G3D thermal trip_point_1 65000 -> 87000 (else exynos_tmu PI controller panics under load), then `echo 18500000.mali > /sys/bus/platform/drivers/mali/unbind`, `echo panfrost > .../driver_override`, `echo 18500000.mali > /sys/bus/platform/drivers/panfrost/bind`.
- Result: `[drm] Initialized panfrost 1.1.0 ... minor 1`, /dev/dri/renderD128, "Exynos DVFS: 9 OPPs 130-858 MHz", shader_present=0xee0cee. Phone stable after. Log: ops/reports/k20-handover.log.
- NOT tested here: rendering (no Mesa/userspace yet; later VERIFIED on r22 with Mesa 26.3: GNOME accelerated, eglinfo renderer Panfrost), sustained load (still untested) (old line had a GPU/TMU deadlock; the tmu-fix patch is in this build).
