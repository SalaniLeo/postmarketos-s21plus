# t2s_drm 1.4 - TE-synced flips + per-rectangle damage

## 2026-11-24: zero copy (installed by hand, not packaged)
Installed: this `t2s_drm.ko` (sha256 43a72d43...) over the r23 package file in
`/lib/modules/<ver>/kernel/drivers/video/fbdev/exynos/dpu30/`; original (62b6cf27...) and old init script in
`/home/user/steam-exp/archive/2026-11-24-t2s_drm-r23/`. `/etc/init.d/t2s-drm` (=
pmaports/current/device-samsung-t2s/t2s-drm.initd) sets the DQE swap matrix, swap_rb=0, zero_copy=1 after
modprobe (only if the matrix reads back), and clears them on stop; `T2S_ZERO_COPY=0` disables.
Reinstalling the linux-samsung-p3s r23 package restores the old module: package as kernel r24 later.
Reboot check (2026-11-24): zero_copy=Y, swap_rb=0, matrix set by the init script; login screen normal (user).
Each new client fb logs one "scanned out directly" line (~200 during GDM startup, then a few).

`t2s-drm-zero-copy.patch` (on top of import-cached, = `t2s_drm.c.import-cached`); module param `zero_copy`
(0644, default off). A full-screen client fb (XRGB/ARGB8888, linear, offset 0) is mapped once with
`dma_map_sg()` on the device the decon's own fb is mapped for (dsim; same call ION uses), and the exported
`decon_pan_display()` is called with a copy of the fb_info whose `smem_start` is that address and
`xres_virtual` = pitch/4. No dpu.ko change, no flashing.
- Unexported decon/DPP functions are not called: dpu.ko is ThinLTO-built and they are internalized ('t'
  in kallsyms), so their ABI is not reliable.
- `decon_pan_display()` always uses RGBA_8888 (R at byte 0); XRGB8888 has B there. Fix: swap R/B in the DQE
  gamma matrix and copy without swapping, so both paths show correct colours:
  `echo 1,0,0,65536,0,0,65536,0,0,65536,0,0,0,0,0,0,0 > /sys/class/dqe/dqe/gamma_matrix` (root) and
  `swap_rb=0`. Survives decon blank/unblank (DQE context restored on enable); lost on reboot.
- Safety: the fb the decon reads stays referenced until another buffer is latched; before power-off the
  decon is pointed back at its own buffer (full copy), so it never reads a released fb (an IOMMU fault
  panics this kernel). Mapping not contiguous or pan_display error -> copy path (logged).
- DPP cannot rotate RGB by 90 degrees (`dpp_check_limitation`), so gamescope must still composite.

| Gamescope session, Big Picture, Right/Left stimulus, same session A/B | copy | zero copy |
|---|---|---|
| frames to the panel (stats windows of 120) | 58/s | 72/s |
| CPU copy per frame | 3.0 ms | 0 |
| send (pan_display incl. TE wait) | 6.9 ms | 2.7 ms |
Checked by the user: login screen and Steam colours normal. Session exit and screen-off (disable path with a
client fb shown) ran without errors. Steam was stopped twice by the guard at GPU 82-83 C (limit 82),
which also happened before this change.

## 2026-11-24: cached reads of imported buffers (hot-loaded test, not packaged)
`t2s-drm-import-cached.patch` (on r23 = `t2s_drm.c.r23`): framebuffers imported via dma-buf (gamescope's Vulkan
scanout images) also get the cached read alias, with a page array built from the attachment's sg_table. Before,
only own shmem buffers had it and imported ones were read through the write-combined vmap.
Built against the r23 tree (`make SRC=~/.cache/s21plus-kbuild/r23/Proton-a0d7.../ SYMVERS=<that>/out/Module.symvers`),
CRCs equal the installed r23 module plus `__sg_page_iter_start/next` from r23 Module.symvers. Loaded by hand
(gdm stop, rmmod, insmod /tmp/t2s_drm-test.ko, gdm start); a reboot returns to the packaged r23 module.
| Gamescope session, Big Picture, 2400x1080 | r23 module | patched |
|---|---|---|
| copy per frame (stats) | 14-17 ms | 3.3-3.9 ms |
| send (TE wait) | ~6 ms | ~6.5 ms |
| frames to the panel | ~30/s | ~40/s (44/s with Steam `vblank_mode=0`) |
te_sync 0/1 made no difference. Still to check: colours/stale areas confirmed by the user, long-run stability.


Source: `t2s_drm.c` (r22 copy: `t2s_drm.c.r22`). Kernel patch for r23: `t2s-drm-te-sync.patch`
(applies after `t2s-drm-decon.patch`, `t2s-drm-swap-rb.patch`, `t2s-drm-vblank.patch`).

## Why (ops/logs/2026-11-17-gpu-trace.json, re-analysed)
- `decon_pan_display()` (decon_dsi.c) waits in `decon_wait_for_vsync()` for the panel TE; the ~5 ms
  median "send" is TE waiting, and `decon->vsync.timestamp` holds that TE time.
- The r22 software vblank runs at an arbitrary phase to TE: send-end phase after a tick was spread
  over 0-8 ms. Flip events (next tick) did not match when frames were latched.
- Send-start gaps during activity: 197 x 1 period, 149 x 2, 104 x 3 (8.333 ms periods); no second
  had more than 85 sends.
- Damage: current + previous frame merged into one bounding box before the back-buffer copy.

## Changes
| Param (0644) | Default | Effect |
|---|---|---|
| `te_sync` | 1 | After each pan_display, vblank epoch = TE timestamp; flips that sent a frame complete from the send worker with that TE's sequence/time. 0 = r22 behaviour (event on next tick). |
| `multi_damage` | 1 | Damage clips kept as up to 8 rectangles (merged only when no extra pixels), back buffer updated per rectangle. 0 = one merged box per commit. |
- hrtimer re-phases to the epoch on every tick (no double tick within half a period).
- `get_vblank_timestamp` never goes behind the last counted vblank (avoids a u64 wrap in
  `drm_update_vblank_count` after a re-phase).
- `stats=N` log adds average rectangles per frame and TE lock count.

## Build (verified 2026-11-17)
`make` here, against the prepared r22 tree of ops/camera/mcd-shim/VERIFY.md.
`r22-t2s-drm.symvers` = r22 module imports + `drm_crtc_vblank_put` 0x646f5154 (exported by r22
vmlinux; CRC from genksyms in the same tree, which reproduces the known r22 CRCs of
drm_crtc_vblank_get 0xdf00ea79 and drm_crtc_handle_vblank 0xdc43037a).
- vermagic `5.4.302-ProtonPlus-v6.1.0 SMP preempt mod_unload modversions aarch64` = r22.
- Imports vs r22 t2s_drm.ko: + drm_crtc_vblank_put, - hrtimer_forward; all CRCs match r22.

## Result on the phone (2026-11-17, hot-swapped, uncontrolled normal use, 25 s trace)
Trace: ops/logs/2026-11-17-t2s-drm-1.4-trace.txt; compare: `python3 -I compare-trace.py <r22 json> <trace>`.
| Metric | r22 (40 s) | 1.4 (25 s) |
|---|---|---|
| Consecutive sends 1 period apart | 40% | 66% |
| ... 2 periods | 30% | 29% |
| ... 3+ periods | 30% | 5% |
| Send worker p50 / p95 ms | 5.02 / 8.19 | 2.19 / 8.93 |
| Flip event vs frame latched, p50 / p95 ms | 3.27 / 6.01 | 0.03 / 0.06 |
| Max sends in one second | 82 | 113 |
- Every stats window: all frames TE-locked; 1.1-2.3 rectangles/frame. No t2s_drm errors in dmesg.
- Workloads differ (uncontrolled), so frame-rate numbers are indicative; the event-to-latch alignment is
  the direct effect. Visual check (colours, stale areas) pending user confirmation.

## Test
`./hotswap.sh test` (ends the GNOME session, loads the test module from /tmp with stats=240),
`./hotswap.sh restore` or a reboot returns to the packaged r22 module.
A/B on the running test module: `echo 0 | sudo tee /sys/module/t2s_drm/parameters/te_sync`.
Check: colours, no tearing/stale areas (multi_damage), dmesg stats (send us, TE locks),
same trace method as graphic-driver.md (send-start gaps in periods, event-to-TE phase).
