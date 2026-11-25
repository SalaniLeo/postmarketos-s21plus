# Front camera (HAL-free) - persistent

Status 2026-11-16: WORKING (user: "extremely better, flawless" on the live setup; persistent install added the
same night). The front camera (S5K3J1) is a PipeWire video source "Front camera": GNOME Camera (Snapshot) and
other PipeWire camera apps can use it. Rear telephoto works too but is not in the default set; rear wide and
ultrawide need the ISP (3AA/DDK) path and do not work.

Install: part of install-bundle phase `camera` (in `./install.sh all`). On an existing install: `./deploy.sh`.
Remove: `./rollback.sh`, then reboot (the camera modules cannot be unloaded).

## What runs
- `t2s-camera` (OpenRC, default runlevel, after t2s-dm/t2s-torch): loads from /usr/lib/t2s-camera/modules
  t2s_mcd_shim, fimc-is, is-cis-{2ld,3j1,gw2,imx563}, t2s_csis_clr (rpmfix), is-actuator-ak737x (i2con 5).
  Bootloop guard: /var/lib/t2s-camera/loading before the first insmod, removed when done; if it survives a
  crash the next start writes `disabled` and skips the camera. Log /var/log/t2s-camera.log.
- `t2s-camd` (root, supervise-daemon): waits for /run/user/<uid>/pipewire-0, publishes "Front camera",
  starts `/usr/lib/t2s-camera/iscap` while an app streams (logs /run/t2s-camera), reconnects after re-login.
  Config /etc/conf.d/t2s-camd (T2S_CAMD_USER, T2S_CAMS). Log /var/log/t2s-camd.log.
- udev: /etc/udev/rules.d/60-persistent-v4l.rules (system copy + skip for exynos-is: v4l_id must not open
  the raw nodes) and 99-t2s-exynos-is-lock.rules (raw nodes root-only). WirePlumber:
  /etc/wireplumber/wireplumber.conf.d/51-t2s-hide-raw-camera-nodes.conf.
- Firmware /lib/firmware/{is_lib,is_rta,is_mcu_fw,setfile_*}.bin (manifest /var/lib/t2s-features/camera-fw.files).

## Image pipeline (iscap -P 0, see ops/camera/camd/README.md)
3648x2736 RAW10 -> 4x4 binning to 684x912 portrait (mirrored), per-colour hot/dead pixel correction, 3x3
chroma denoise, gray-world white balance, gamma. Auto exposure over CIS I2C (exposure, then gain to 4x, then
down to 10 fps, then gain to 16x). Contrast autofocus with the AK737x actuator. ~17 ms per frame (8 threads).

## Notes
- Torch: fimc-is claims pin gpg0-4 at probe; t2s-camera stops t2s-torch around the module load and restarts it.
- Sources and history: ops/camera/ (capture/, camd/, csis-clr/, mcd-shim/). Prebuilt binaries in
  install-bundle/files/camera were built on the phone (gcc, -O3 -march=armv8.2-a) from ops/camera/capture/iscap.c
  and ops/camera/camd/t2s-camd.c.
