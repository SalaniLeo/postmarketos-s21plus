# r22 - DRM polish (t2s_drm colour order + software vblank)

- Status: GOOD
- Built: 2026-11-16 ~13:00 UTC, parent r21. Log: ../../ops/reports/k22-build.log
- Changes: `t2s-drm-swap-rb.patch` (red/blue swap fix for the panel's byte order), `t2s-drm-vblank.patch` (software vblank hrtimer at 120 Hz, module param `vblank`; needed by GNOME Mobile).
- This completes the re-add of all 11 old patches (r19 net, r20 GPU, r21 audio, r22 DRM). Camera stays off (Makefile blanked).
- DTB: r18's. Images: images/ (see SHA256SUMS).
- Test: boots; staged display load; draw bars with tools/drm-bars.py and check colour order (red,green,blue,white,black,yellow left to right; previous r18-r21 order as seen by the user was not checked for swap); /sys/module/t2s_drm/parameters/vblank; then panfrost hand-over as in r20.
- Recovery: re-flash r21 (`kernels/r21/images`).

## Test result (2026-11-16 14:13) - GOOD
- Flashed kernel-only: boots (#23). Staged display load OK (ops/reports/k22-load.log): panel ready 1080x2400, params present: swap_rb=1, vblank=Y (software vblank on), stats, strip_cpus.
- Colour order with swap_rb=1, drm-bars.py (red,green,blue,white,black,yellow): user confirmed CORRECT (rgbwby).
- Panfrost hand-over as in r20 works on r22: renderD128, 9 OPPs 130-858 MHz, 26 C after (ops/reports/k22-handover.log).
- This completes the re-add of all old kernel patches. Next: userspace reinstall (see ../HANDOFF.md).

## Userspace on r22 (2026-11-16 15:00) - CURRENT KERNEL
- Full userspace reinstalled and verified on r22 incl. a cold boot: GNOME Mobile via GDM, Panfrost rendering (GNOME accelerated; render was untested in r20), Wi-Fi connect, hci0, sensors/autorotate, ambient light, audio brought up silent. See ../HANDOFF.md and ../../install-bundle/README.md.

## Prepared for r23 (2026-11-18) - built as ../r23 (NOT flashed), see ../r23/README.md
Two GPU hang fixes, in `patches/` but not listed in `APKBUILD` (r22 as built does not contain them):
- `panfrost-job-timeout-backport.patch`: upstream 1a11a88cfd9a + a17d609e3e21 + 5bc5cc2819c2 (5.10/5.11). On r22,
  `drm_sched_job_timedout()` takes the bad job off the mirror list before calling `panfrost_job_timedout()`; when two
  slots time out together, the slot losing `mutex_trylock(reset_lock)` returns without putting its job back, so the
  job is never resubmitted or cancelled and its fence never signals (gnome-shell stuck in DRM_IOCTL_SYNCOBJ_WAIT,
  `ops/gpu/vulkan/logs/2026-11-17-vkmark-hang2.log`). Now every timed-out queue is stopped by its own handler and a
  single reset work item resets the GPU and restarts all queues.
- `drm-sched-async-entity-kill.patch`: kill path of upstream 2fdb8a8f07c2 (6.2). On SIGKILL with queued jobs,
  `drm_sched_entity_kill_jobs()` waited uninterruptibly for each job's dependencies inside `drm_release()` (DRM global
  mutex held), so a lost fence blocked every DRM open (`2026-11-17-vkmark-deadlock.log`). Now done with fence
  callbacks + a work item. Adds `drm_sched_job::kill_work`: gpu-sched.ko and panfrost.ko must come from the same build.

Compile check: both modules build without new warnings as out-of-tree modules against the prepared r22 tree
(`~/.cache/s21plus-kbuild/mcd-shim/...`, clang, `KCFLAGS=-include <patched>/include/drm/gpu_scheduler.h`); full
kernel build not done. Patched tree: `~/.cache/s21plus-kbuild/panfrost-timeout/` (git, r22 + 2 commits).

r23 build: append both file names to `source=` after `panfrost-g78-dvfs-tmu-fix.patch` (order matters only relative
to the panfrost-g78 patches), `pmbootstrap checksum`, build, make images as usual.
r23 test, after the normal r22 checks (boot, display, panfrost hand-over, GNOME):
1. `dmesg | grep -i panfrost` clean; `t2s-vulkan vulkaninfo --summary`; `ops/gpu/vulkan/tests/run-phone.sh` 23/23.
2. Single fault: `cts/cts-run.sh` with list `dEQP-VK.memory.pipeline_barrier.graphics.host_write_index_buffer.1048576`
   (tiler OUT_OF_MEMORY, one slot). Expect one "gpu sched timeout" and the GPU working afterwards (also true on r22).
3. Two-slot fault: the only known reproducer is the pre-0005 PanVK build (patches 0001-0004 + the payload-restore
   half of 0005) running `vkmark --winsys wayland -p mailbox` without PANVK_DEBUG=sync. Expect js0 and js1
   "gpu sched timeout" lines, then GNOME still responsive and `tests/run-phone.sh` passing.
4. SIGKILL: start `vkmark` (pipelined, no PANVK_DEBUG=sync) and `kill -9` it; `cat /proc/<gnome-shell pid>/wchan`
   must not stay in a syncobj wait and a new `t2s-vulkan vulkaninfo` must start.
Recovery if r23 misbehaves: re-flash r22 (`kernels/r22/images`). Keep SIGINT/SIGTERM-only rules until step 4 passed.
