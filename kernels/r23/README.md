# r23 - GPU hang fixes + t2s_drm 1.4 (TE sync)

- Status: **GOOD, CURRENT** - flashed 2026-11-18 ~20:45 (user present, asked for it), boots, tests below passed
- Built: 2026-11-18 17:37 CET from r22 on the host (`build-host.sh`, Arch clang/LLD 23.1.5; r22 used Alpine clang 23.1.5
  in pmbootstrap), packaged by `package-host.sh` (abuild in the unprivileged chroot of ops/gpu/vulkan, no sudo)
- Base: Proton a0d73239 (5.4.302-ProtonPlus-v6.1.0), banner `#24-postmarketOS`
- Change (one group: GPU/display hang fixes): r22 patches + 4 new ones (APKBUILD `source=` order)
  - `t2s-drm-te-sync.patch` (after t2s-drm-vblank): t2s_drm 1.4, TE-locked vblank, multi-rect damage
    (ops/gpu/t2s-drm; hot-swap tested on r22 2026-11-17)
  - `panfrost-job-timeout-backport.patch`: upstream 1a11a88cfd9a + a17d609e3e21 + 5bc5cc2819c2, a two-slot timeout no
    longer loses a fence (see ../r22/README.md "Prepared for r23")
  - `drm-sched-async-entity-kill.patch`: kill path of upstream 2fdb8a8f07c2, no uninterruptible wait in drm_release
  - `panfrost-mmu-ctx-refcount.patch`: upstream 7fdc48cc63a3, the MMU context (page tables, drm_mm) is refcounted by
    the file, every BO mapping and every job. On r22 a process that exits with GPU jobs still queued (Vulkan app
    stopped by a signal) gets its page tables freed under the running jobs: TRANSLATION_FAULT_LEVEL2 + one job timeout
    on every such exit, and one kernel panic in the timeout path was seen
    (ops/gpu/vulkan/logs/2026-11-18-iconscroll-rootcause/0015b-panic-*.txt). gpu-sched.ko and panfrost.ko must come
    from the same build (drm_sched_job layout changed).
- Config delta vs r22: none (same config file). Modules: 263 (same set as r22), vermagic
  `5.4.302-ProtonPlus-v6.1.0 SMP preempt mod_unload modversions aarch64` (= r22).
- vendor_boot: r07 pmbootstrap ramdisk with its 224 modules replaced by r23 copies + r18 DTB (`../tools/make-images.sh`),
  ramdisk 13189597 B = 0xC941DD < 0xF00000 limit (r22: 0xC94A60), same cmdline and DTB as r22. panfrost, gpu-sched
  and t2s_drm are not in the ramdisk (they load from /lib/modules on the rootfs).
- Module CRC check (offline): every symbol the 39 rootfs-only r23 modules import from vmlinux has the same modversion CRC
  as in r22 (drm_crtc_vblank_put, new in t2s_drm 1.4, matches the r22 symvers the hot-swapped 1.4 module used), so the
  r23 modules also load on the r22 kernel: installing the apk before flashing, or flashing r22 back with it installed,
  does not break module loading.

| File | sha256 |
|---|---|
| images/boot.img | aa541c5177d350c4d1bb29c9b2fc1e3fd4afb0944214bc31133ee4245e3cda36 |
| images/vendor_boot.img | e827687a1c28ed37feadd2e09089f652ad1ef6b602c3d49cd0e001f29ebd7e4f |
| linux-samsung-p3s-5.4.302-r23.apk | 14187c8d6bcd94faec35f5dc208edb1413bf19ce169d0314bd40ca44f0f24b2b (first build lacked usr/share/kernel/samsung-p3s/kernel.release: mkinitfs trigger failed; fixed in package-host.sh) |

Rebuild: `./build-host.sh all` (tree in ~/.cache/s21plus-kbuild/r23), `./package-host.sh`, then
`../tools/make-images.sh linux-samsung-p3s-5.4.302-r23.apk ../r07/pmbootstrap-images/vendor_boot.img images $PWD/../r18/exynos2100-t2s.dtb`.

## Flash (user only)
1. Modules first (the running r22 keeps working with them, see CRC check):
   `scp kernels/r23/linux-samsung-p3s-5.4.302-r23.apk user@172.16.42.1:/tmp/`
   `ssh user@172.16.42.1 'sudo apk add --allow-untrusted /tmp/linux-samsung-p3s-5.4.302-r23.apk && sync'`
2. `ssh user@172.16.42.1 'sync; sudo poweroff'`, then Download mode as for earlier flashes (Vol Up + Vol Down while
   connecting USB).
3. `heimdall flash --BOOT kernels/r23/images/boot.img --VENDOR_BOOT kernels/r23/images/vendor_boot.img`
   (only these two partitions).

## Test after boot
1. `uname -v` shows `#24-postmarketOS`; GDM/GNOME comes up; `dmesg | grep -i panfrost` clean;
   `cat /sys/module/t2s_drm/parameters/te_sync` = Y.
2. `ops/gpu/vulkan/tests/run-phone.sh` 23/23 (ICD=/usr/share/t2s-vulkan/icd.json).
3. Exit with queued jobs (the r22 fault): 5x `ops/gpu/vulkan/tests/guarded-run.sh 60 env GSK_RENDERER=vulkan gtk4-demo --run iconscroll`:
   no "Unhandled Page fault" / "gpu sched timeout" in dmesg (on r22 every stop faulted once).
4. Single fault recovery: `cts/cts-run.sh` with a one-line list of a known faulting case, if one exists by then
   (the tiler OOM case of r22 no longer faults with PanVK 0018); GNOME stays responsive.
5. Two-slot fault and SIGKILL: as in ../r22/README.md "r23 test" steps 3-4 (pre-0005 PanVK build for the two-slot
   storm; `kill -9` of a pipelined vkmark, then a new `vulkaninfo` must start). Keep the SIGINT/SIGTERM-only rule
   until step 5 passed.

## Rollback
If r23 does not boot or misbehaves: Download mode, `heimdall flash --BOOT kernels/r22/images/boot.img --VENDOR_BOOT kernels/r22/images/vendor_boot.img`.
r22 boots with the r23 modules on the rootfs (CRC check above); then put the r22 modules back:
`scp kernels/r22/linux-samsung-p3s-5.4.302-r22.apk user@172.16.42.1:/tmp/ && ssh user@172.16.42.1 'sudo apk add --allow-untrusted /tmp/linux-samsung-p3s-5.4.302-r22.apk && sync && sudo reboot'`.

## Test result (2026-11-18 ~20:50) - GOOD
1. `uname -v` `#24-postmarketOS`, GDM up at 17 s, panfrost/gpu_sched/t2s_drm loaded, `te_sync` = Y, no panfrost errors.
2. `run-phone.sh` 23/23 with the system ICD (PanVK 0001-0020).
3. 5x iconscroll SIGTERM stop (headless mutter): no fault.
4. 3x `kill -9` of GTK iconscroll on Vulkan with jobs queued (driver exit wait cannot run): 512 page faults (mappings of
   closed handles) and js0/js1 timeouts, but every process was gone within 0.6-2.2 s (no D state), a new `vulkaninfo`
   started, mutter kept answering. On r22 this exit froze the compositor.
   One `WARN_ON_ONCE` in `kthread_park` (kthread.c:575) from `drm_sched_stop` in the `panfrost_reset` work: the
   reset raced `drm_sched_entity_fini()`, which parks/unparks the scheduler thread of an exiting process (same window
   upstream until the workqueue scheduler). Recovery completed; only seen with SIGKILL during a fault storm.
Rollback (not needed): see "Rollback".
