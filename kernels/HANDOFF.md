# Handoff - current state (UPDATED 2026-11-16 ~15:20)

## 1. Install bundle (start here)
Everything done in this project, with all fixes, is installable from scratch with
[`../install-bundle/`](../install-bundle/README.md): `./install.sh phase0` prints the manual steps (flash,
ssh key, sudo, Wi-Fi), then `./install.sh wifi`, `phase1`, reboot, `phase2`, `phase3`, `quick-settings`,
`phase4` ... `phase8` (or `all`).
`--dry-run` prints the commands only. Step notes behind each phase: [`../scripts/userspace/`](../scripts/userspace/).
Status of every feature: [`../PHONE-RECAP.md`](../PHONE-RECAP.md).

## 2. Phone now (verified read-only 2026-11-16 15:12)
- Kernel r22 (`5.4.302-ProtonPlus-v6.1.0 #23`), r22 boot/vendor_boot flashed, apk linux-samsung-p3s-5.4.302-r22 installed.
- device-samsung-t2s 16-r1 (+ nonfree-firmware 16-r1), firmware-samsung-t2s 3-r0, bubblewrap 0.13.1-r100,
  gtk4.0 4.24.1-r1, Mesa 26.3.0 (G78 relabel applied), GNOME Mobile 48 (gnome-shell-mobile 48.0-r13) via GDM 48.
- Default runlevel includes sshd, t2s-display, t2s-touch, t2s-bluetooth, t2s-drm, t2s-gpu, t2s-dm, t2s-audio
  (T2S_AUDIO=yes), t2s-sensorhub, iio-sensor-proxy (custom binary, T2S_LIGHT_SCALE=1.5), t2s-batlimit,
  t2s-screenshot, t2s-torch; no dropbear, no usb-signaller.
- Quick Settings extensions ACTIVE: t2s-autobrightness@local, t2s-batlimit@local, t2s-flashlight@local (user confirmed
  all three; battery protection currently ON = knob 80). Torch LED off.
- Audio: cards registered, sink "Speakers" muted at 0%, event sounds off. Nothing was ever played.
- Cold boot of the whole stack verified (14:42). Autorotate confirmed by the user; ambient light verified.

## 3. Kernel line (registry: [README.md](README.md))
| ver | group | result |
|---|---|---|
| r7 | pristine baseline (pmbootstrap pair) | GOOD |
| r16 | camera Makefile un-blanked, 16 camera modules in the ramdisk | **BAD: no boot** |
| r17 | r7 + t2s-drm-decon | boots; `dpu` froze (DT issue) |
| r18 | r17 + DT with simple-framebuffer | GOOD: display |
| r19 | Wi-Fi/BT: cfg80211 regdom, bt hci-sock, PID_NS | GOOD |
| r20 | GPU: panfrost-g78 + dvfs + tmu-fix | GOOD |
| r21 | audio: vts-mailbox, unbound-prince, audio-dt-enable, abox-ctl-deadlock | GOOD |
| r22 | DRM polish: t2s-drm-swap-rb, t2s-drm-vblank | **GOOD, CURRENT** |
Next free pkgrel: r23. Live recipe: pmbootstrap cache `~/.local/var/pmbootstrap/cache_git/pmaports/device/downstream/linux-samsung-p3s/` (= r22).

## 4. Key findings (keep)
- Camera: r16 did not boot, most likely because its vendor_boot ramdisk exceeded 15 MiB (overlaps the DTB), not the driver.
  2026-11-16: r16 camera modules + `t2s_mcd_shim` load and probe on r22 by hand (ops/camera/README.md, load-camera.sh).
  Never put camera modules in the ramdisk; check ramdisk_size < 0xF00000 before any flash.
- `images/boot.img` (kernel postmarketos-t2s r0) never booted pmOS; the r7 pair from pmbootstrap's chroot was the real baseline.
- `dpu` freeze = DTB lacked `simple-framebuffer`; the device-package DTB (`r18/exynos2100-t2s.dtb`) fixes it.
- Display stack load order: s2mpb02_regulator s2dos05_regulator mcd_panel_s6e3fab dp_ext_func hdcp2 dpu t2s_drm
  (`dpu` pulls in Samsung's mali_kbase). The device package's blacklist + services enforce this.
- GPU hand-over (t2s-gpu): G3D thermal trip_point_1 65000 -> 87000 FIRST, unbind 18500000.mali from `mali`,
  driver_override=panfrost, bind. Else the thermal PI controller panics under load.
- Mesa 26.3 changed the Panfrost model table (72-byte entries): t2s-mesa-g78 in device 16-r1 handles both layouts.
  `GL_RENDERER` shows "Mali-G57 MC14 (Panfrost)" because of the relabel.
- Audio bring-up (t2s-audio) boots the ABOX DSP, has a freeze/deadlock risk: guarded (inprogress marker, 300 s).
- Never put test modules in /lib/modules (udev autoload -> bootloop). On a bare rootfs test from /tmp/m with
  `modprobe -d /tmp/m -S 5.4.302-ProtonPlus-v6.1.0`. `sync` before reboot/flash; never two forced reboots in a row.
- fbdev (/dev/fb1) is unwritable once t2s_drm loads; draw via DRM (`tools/drm-bars.py`).
- Patch copies in `pmaports/current/linux-samsung-p3s/` (and some files under `pmaports/current/`) carry a bogus
  "no longer up to date" header; build from `kernels/rNN/patches/` or the pmbootstrap cache.
- Userspace pitfalls (usb-signaller, dropbear, tmpfs /tmp, sudo-rs, bubblewrap/glycin, polkit, sensor guard): see
  the bundle README "Pitfalls".

## 5. Restore access after a rootfs flash (user types the phone password)
```
ssh-keygen -R 172.16.42.1
ssh-copy-id -o StrictHostKeyChecking=accept-new -o IdentitiesOnly=yes user@172.16.42.1
ssh -t user@172.16.42.1 'echo "user ALL=(ALL) NOPASSWD: ALL" | sudo tee /etc/sudoers.d/t2s-nopasswd && sudo chmod 440 /etc/sudoers.d/t2s-nopasswd && sync'
```
Kernel-only flash (`heimdall flash --BOOT boot.img --VENDOR_BOOT vendor_boot.img`) keeps the rootfs.
Flashing is done by the user only. Never touch EFS/SEC_EFS/CPEFS/BOOTLOADER/PARAM/UP_PARAM/RADIO.

## 6. Next steps
1. Speaker playback test when the user is present (unmute commands in the bundle README; never above raw 817).
2. Suspend/resume with the sensor hub; sustained GPU load (glmark2) with thermals watched.
3. Package the userspace fixes into device-samsung-t2s 17 (UCM "Speakers" comment, Pulse rename, polkit override,
   overlays, sensor hub, light proxy, torch adapter, extensions) so a device package upgrade does not revert them.
4. Re-deploy the remaining old optional features from the archive (display colour, MTP...) and re-verify each.
   Haptics + OSK haptics are done (features/haptics-vibra, features/osk-haptics).
5. Camera: write the raw capture tool (ops/camera/README.md, Next step).

## History
The detailed day log (03:30 restart notes, step-by-step userspace progress 14:25-14:58) was replaced by this
summary on 2026-11-16 15:20; per-version details are in `rNN/README.md`, per-step userspace details in
`../scripts/userspace/*.md`, logs in `../ops/reports/`.
