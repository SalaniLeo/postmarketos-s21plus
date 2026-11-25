# Kernel version registry

Start here next session: [HANDOFF.md](HANDOFF.md) (state of the phone, next steps).

**Current (2026-11-25): r23 kernel image + r24 modules** (apk `r24/linux-samsung-p3s-5.4.302-r24.apk`, same CRCs; r24
only changes panfrost). Images: `r23/images/` (r22 kept in `r22/images` for rollback). Next free pkgrel: r25.
Full reinstall from scratch: [`../install-bundle/README.md`](../install-bundle/README.md).

One directory per kernel build, named by pkgrel (`r7` = `linux-samsung-p3s-5.4.302-r7`).
Each has a `README.md` saying exactly what is in it and whether it boots.

Base source for all: ProtonKernel/Proton `a0d73239d600d9ec89e7ac4775d2139d4d61290e` (5.4.302-ProtonPlus-v6.1.0).

## Rules
1. A pkgrel is never reused. Every build that can reach the phone gets a new number (r16 was built twice: avoid).
2. One logical change per version, so a bad boot points at one change.
3. Before flashing: create `kernels/rNN/` with README (status `UNTESTED`), config, patch list, apk copy.
4. After testing: set Status to `GOOD` / `BAD` and record the symptom. Never delete a BAD entry.
5. Only flash boot + vendor_boot with heimdall. Never touch EFS/SEC_EFS/CPEFS/BOOTLOADER/PARAM/UP_PARAM/RADIO.
6. Keep the last GOOD apk and its boot/vendor_boot images so recovery is a re-flash.

## Index
| ver | built (UTC) | change vs previous | modules | vmlinuz sha256 | status |
|---|---|---|---|---|---|
| [r7](r07/README.md) | 2026-11-13 10:57 | pristine pmaports (v0): statx + faccessat2 compat | 259 | 0178c528b224 | GOOD (booted 2026-11-16 with pmbootstrap pair; USB gadget up) |
| r8 | 11-13 11:46 | + bt-sock-reclassify-no-bug | 259 | eb638a1afe44 | superseded |
| r9 | 11-13 12:18 | (same patch set as r8) | 259 | 97a8dcdb4a1c | superseded |
| r10 | 11-13 12:46 | bt-sock-reclassify -> bt-restore-hci-sock | 259 | 9e21e8f90059 | superseded |
| r11 | 11-13 14:45 | + t2s-drm-decon, cfg80211-reg-null-regdom | 260 | c8774d1ebef2 | superseded |
| r12 | 11-13 16:39 | (same patch set as r11; config/module change) | 262 | 6c76e0e94980 | superseded |
| r13 | 11-13 18:08 | + panfrost-g78 | 262 | eea2413349d6 | superseded |
| r14 | 11-13 18:43 | (same patch set as r13) | 262 | cb45220e54ca | superseded |
| [r15](r15/README.md) | 2026-11-14 16:08 | audio/DRM fixes (patch list not in log, see r15 README) | 263 | 51c90434d798 | GOOD (old line; superseded by r22) |
| [r17](r17/README.md) | 2026-11-16 02:31 | r7 + t2s-drm-decon only (restart line) | 260 | see README | boots; dpu freezes (see r18); images + apk archived (archive/not-working-2026-11-16/kernels/r17/) |
| [r18](r18/README.md) | 2026-11-16 | r17 kernel + DT with simple-framebuffer (vendor_boot only) | 260 | same as r17 | GOOD: display modules load, card0 up |
| [r19](r19/README.md) | 2026-11-16 | Wi-Fi/BT group: cfg80211 regdom + bt hci-sock, PID_NS | 260 | see README | GOOD (Wi-Fi scan OK, BT socket OK) |
| [r20](r20/README.md) | 2026-11-16 | GPU group: panfrost-g78 + dvfs + tmu-fix, DRM_PANFROST=m | see README | see README | GOOD (panfrost binds, renderD128; render untested) |
| [r21](r21/README.md) | 2026-11-16 | audio group: vts-mailbox, unbound-prince, audio-dt-enable, abox-ctl-deadlock-fix | see README | see README | GOOD at boot level (audio function later verified on r22: DSP boots, cards register) |
| [r22](r22/README.md) | 2026-11-16 | DRM polish: t2s-drm-swap-rb + software vblank (all old patches back) | see README | see README | **GOOD, CURRENT**: colours right, vblank on, panfrost binds; full userspace (GNOME/GDM, GPU, sensors, audio silent) verified incl. cold boot |
| [r23](r23/README.md) | 2026-11-18 16:37 | GPU hang fixes (panfrost timeout backport, async entity kill, MMU context refcount) + t2s_drm 1.4 TE sync; host build (build-host.sh, package-host.sh) | 263 | see README | GOOD, CURRENT boot image (flashed 2026-11-18; SIGKILL with queued GPU jobs recovers) |
| [r24](r24/README.md) | 2026-11-25 | panfrost: null-address scratch page, 8 GB GPU VA, job_timeout_ms parameter | 263 | see README | **GOOD, CURRENT modules** (apk on the r23 image; 23/23 Vulkan, Cyberpunk runs) |
| [r16](r16/README.md) | 2026-11-15 23:08 | camera Makefile un-blanked: fimc-is + 15 sensor modules | 279 | b2726a96c5f8 | **BAD: phone no longer boots**; images + apk archived (archive/not-working-2026-11-16/kernels/r16/) |

"superseded" = built and installed during bring-up; per-build results were not recorded. r7-r14 patch sets come from the pmbootstrap build log (checksum verification lines).

## After flashing a rootfs (userdata) - what is lost and how to restore
Flashing `images/rootfs-sparse.img` resets everything on the phone (SSH key, sudo, host keys, all setup).
Restore (user types the phone password once each):
1. `ssh-keygen -R 172.16.42.1` (new host key)
2. `ssh-copy-id -o IdentitiesOnly=yes user@172.16.42.1`
3. `ssh -t user@172.16.42.1 'echo "user ALL=(ALL) NOPASSWD: ALL" | sudo tee /etc/sudoers.d/t2s-nopasswd && sudo chmod 440 /etc/sudoers.d/t2s-nopasswd'`
4. Host side, if ping fails: `sudo ip addr add 172.16.42.2/24 dev <usb iface>` (usually already set).
Kernel-only flashes (`--BOOT --VENDOR_BOOT`) keep all of this.
Never force-reboot twice in a row while the rootfs is mounted: it can leave the loop rootfs needing repair (boot loop seen 2026-11-16).

## Plan: re-adding the old patches, grouped by subsystem (chosen 2026-11-16; DONE, all four groups GOOD)
Base: r18 (GOOD). Each group = one version; if a group fails to boot it is split.
| ver | group | patches / config |
|---|---|---|
| r19 | Wi-Fi + Bluetooth | cfg80211-reg-null-regdom, bt-restore-hci-sock; CONFIG_PID_NS=y |
| r20 | GPU | panfrost-g78, panfrost-g78-dvfs, panfrost-g78-dvfs-tmu-fix; CONFIG_DRM_PANFROST=m |
| r21 | audio | vts-mailbox-no-mask-read, unbound-prince-t2s, t2s-audio-dt-enable, abox-ctl-deadlock-fix |
| r22 | DRM polish | t2s-drm-swap-rb, t2s-drm-vblank |
Images for every version use the r18 DTB (`r18/exynos2100-t2s.dtb`): `tools/make-images.sh <apk> r07/pmbootstrap-images/vendor_boot.img rNN/images $PWD/r18/exynos2100-t2s.dtb`.
