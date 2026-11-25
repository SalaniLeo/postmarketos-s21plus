# Vulkan on the Mali-G78 (PanVK, Valhall v9, Job Manager) - Galaxy S21+

Status 2026-11-24: **r16 is installed as the system Vulkan driver** (native apk
`t2s-vulkan 27.0.0_git20261123-r3`, Debian chroot too). r16 = r15 + [0007](candidate/0007-r16-compute-task-split.patch):
compute jobs are split into per-core tasks; r15 ran every 2D dispatch on one shader core (full-screen compute
~10x faster, gamescope UI smooth; `../../logs/2026-11-24-driver-r16-gamescope/README.md`).

Previous: r15 (native apk
`t2s-vulkan 27.0.0_git20261123-r2`, Debian via `scripts/install-debian-driver.py`). r15 = r14 +
[0006](candidate/0006-r15-present-spin-pipelining-queries.patch): no busy-spin in vkQueuePresentKHR on
Linux 5.4 (frees ~1 CPU core in games), vertex/tiler jobs may overlap earlier fragment jobs on DRM (two
tiler heaps), occlusion queries no longer split render passes. DRG menu FPS unchanged (GPU-bound, 31 fps);
the GPU time is mostly one compute shader (see `../../logs/2026-11-23-driver-r15/README.md`). r14 = r13 +
[0005](candidate/0005-bi-ra-no-coalesce-pinned-collects.patch): a register-allocation fix for MRT shaders that
discard (DRG's false colours; see `../../logs/2026-11-23-drg-colors/README.md`). r13 notes: r13 = r11 +
[0003](candidate/0003-d3d12-memory-types-and-alloc-logging.patch) +
[0004](candidate/0004-d3d12-defaults.patch): on this legacy DRM kernel the memory layout is pure UMA
(no DEVICE_LOCAL-only type) and the coherent type is also reported HOST_CACHED, so D3D12
(vkd3d-proton, e.g. Cyberpunk 2077) works with no environment overrides. Opt out:
`PANVK_DEBUG=no_uma,no_host_cached`. Checked on r13: D3D12 probe (UMA 1, FL 11_0), D3D11 probe
(FL 11_0), Deep Rock Galactic and Cyberpunk start via Steam, vkcube under gamescope (dma-buf import).
Debian backup: `/home/user/system-d3d11-r11/debian-backup-1795448964397696673`; native rollback:
reinstall the r11 apks from `pkg/apk/`. Previous status (r11, 2026-11-21) follows. The native musl driver and Debian glibc driver
are built from the same D3D11-capable source. This remains experimental and
nonconformant. The kernel and existing Panfrost OpenGL libraries are unchanged.
GTK defaults remain on OpenGL (`GSK_RENDERER=gl`).

## System driver and D3D11 defaults (2026-11-21)

- Native applications discover r11 through the installed system ICD. Debian
  applications discover the matching glibc build through
  `/etc/vulkan/icd.d/t2s_panvk_icd.aarch64.json`, pointing to
  `/usr/local/lib/t2s-vulkan/libvulkan_panfrost.so` inside Debian.
- Steam's ARM64 Proton launcher now selects DXVK by default when the D3D11
  environment helper is installed. No per-game driver override is required.
  `T2S_DXVK=0 %command%` retains WineD3D as an explicit compatibility fallback.
  The helper retains codecs and DXVK memory settings, but no longer sets
  `VK_DRIVER_FILES`; caller-supplied overrides remain supported.
- An installed Windows probe created a hardware D3D11 **feature-level 11.0**
  device. Loader diagnostics confirmed the Debian system ICD and library were
  used without a per-process driver override. The D3D11 DLL matched Proton's
  native ARM64 DXVK DLL. This is device-creation validation; game rendering
  was not repeated during this deployment. Existing compressed-texture
  accuracy limitations and missing Vulkan features remain. D3D12 support was
  not added, and general D3D11 compatibility is not established.
- Installed native validation passed 25/25 offscreen checks, Wayland
  swapchain/pixel readback, GLES information, GLES gears, a short glmark2 scene,
  and GTK with both GL and Vulkan renderers. No new kernel GPU faults were
  recorded; maximum GPU temperature was 36 C across the installed native and
  Windows checks. OpenGL library hashes and port service states matched the
  pre-install snapshot. Private test clients/compositor exited; screen off,
  audio muted; no clock settings changed.
- The previous failure was a **Mesa demos application bug**, reproduced with
  the old driver. A headless seat reports zero input capabilities; Mesa demos
  9.0.0 unconditionally destroyed a NULL `wl_keyboard`. The
  [source fix](tests/mesa-demos-headless-keyboard.patch) guards keyboard
  creation/destruction. The corrected demo is installed in
  `/usr/local/bin/es2gears_wayland`, ahead of the original in PATH. Build with
  `scripts/build-gears-fix.py` using the unpacked upstream 9.0.0 source and the
  build root's EGL/GLES/libdecor/xkbcommon development dependencies.
- Rebuild the system driver with `scripts/build-debian.py --libc musl` against
  `mesa-d3d11-candidate` and `--tools-build build-tools`. The native SHA256 is
  `d22a4b7f8f43c082b14b99e9d7883694fdebbb5d877d4fd41bbd348ed5e94d79`.
  `pkg/make-apk.sh` packages the release driver. The debug subpackage explicitly
  retains the previous Mesa 26 diagnostic baseline, rather than pretending the
  release build has assertions.
- Previous native APKs are preserved on the phone under
  `/home/user/system-d3d11-r11/rollback`. The latest Debian backup path is in
  deployment metadata.
  `scripts/rollback-debian-default.py BACKUP` restores its files when run with
  sudo on the phone; native rollback requires reinstalling the three preserved
  Mesa 26 APKs. The isolated glibc r11 prefix is also retained.
- Final status,
  native installed checks,
  Windows installed check,
  default loader proof,
  old-driver gears backtrace.

## Steam runtime performance update (2026-11-21)

- The initial performance deployment replaced r10 in the isolated Debian
  runtime. The subsequent system deployment above now makes matching r11
  builds the native and Debian system Vulkan defaults.
- The changes reuse unchanged packed draw flags, avoid redundant vertex-uniform
  uploads, share exported completion fences, and reuse idle native-Panfrost
  memory objects. The memory cache retains at most eight BOs / 64 MiB total,
  makes their pages purgeable, and drains on allocation failure. Imports,
  exports, zero-initialized and capture/replay allocations bypass reuse.
- Command buffers recorded with `ONE_TIME_SUBMIT` skip the additional 352-byte
  pristine payload copy per draw. Reusable command buffers retain restoration.
  [Vulkan's recording contract](https://docs.vulkan.org/refpages/latest/refpages/source/VkCommandBufferUsageFlagBits.html)
  permits this because each such recording is submitted once.
- Five paired offscreen rounds, CPU 4 fixed at 1.56 GHz and GPU at 403 MHz:

| Main-thread CPU cost | r10 median | r11 median | Reduction |
|---|---:|---:|---:|
| Record 1,024 draws, repeated state | 354.2 us | 259.9 us | 26.6% |
| Record 1,024 draws, changing push constants | 381.0 us | 338.6 us | 11.1% |
| Record 1,024 one-time draws, repeated state | 355.9 us | 218.5 us | 38.6% |
| Record 1,024 one-time draws, changing constants | 383.3 us | 302.7 us | 21.0% |
| Repeat a 1 MiB allocation/free | 1,050.8 us | 14.4 us | 98.6% |

- Draw samples compare rendered pixels. These are short, warm microbenchmarks;
  **game FPS and sustained performance remain unmeasured**. DRG and Poly Bridge 2
  were uninstalled. Steam was temporarily closed to remove download contention
  and reopened afterward. The phone screen was kept off; audio remained muted.
  Original clock settings were restored. The final comparison's immediate
  readback saw a temporarily higher effective CPU minimum; settled readbacks
  matched the saved settings, recorded separately in the evidence.
- Validation: **147 checks passed, seven unsupported, zero failed and zero kernel
  GPU faults**. Coverage includes the existing draw/compute, GS/tessellation/XFB
  and layered checks, memory allocation, dynamic graphics state, HDR/MRT, zero
  initialization, exported-memory isolation, parallel allocations, semaphore
  fanout and repeated command buffers within one submission. A pixel-checked
  smoke run also passed through the installed runtime. Windows/game validation
  was not repeated; the previous game's Wine prefix had been removed.
- Measurements and validation,
  paired raw samples,
  deployment and rollback backup.
  Restore the backed-up `libvulkan_panfrost.so` and `driver.json` while clients
  using this runtime are stopped to return to r10.
- The [full source port](candidate/0001-linux-drm-port.patch) now includes r11.
  [0002](candidate/0002-r11-performance.patch) records the incremental changes
  from r10. [Binary identity](candidate/driver-glibc.json) records their hashes.
  Known BC texture accuracy limitations remain; this update adds no D3D12 features.

## D3D11 game path (2026-11-21)

- **Deep Rock Galactic now renders and responds to controls through DXVK on
  the Mali GPU.** Its room, weapon and HUD are visible; movement and jumping
  were verified on the private display. A strict x64 Windows probe creates
  feature level 11.0 on PanVK-G78 without a feature-level override. General
  D3D11/Vulkan conformance is not established; this remains experimental.
- Steam selects this path automatically for Deep Rock Galactic. Inside Debian,
  the isolated runtime is `/home/user/.local/lib/t2s-d3d11`, selected by
  `/home/user/box64-run.sh`. Existing system Mesa libraries were not replaced.
  Other titles retain WineD3D. For another D3D11 title, use Steam launch options
  `T2S_DXVK=1 %command%`; force the original path with `T2S_DXVK=0 %command%`.
  Deployment and original-wrapper backup.
- The installed runtime has no validation clock, affinity or FPS cap. The two
  game checks used 640x360, temporary low clocks and a 15 FPS ceiling for
  correctness/thermal control. This is not a stock-clock game benchmark.
  Original game configs and clocks were restored; test clients and the private
  compositor exited. Audio remains muted.
- Candidate source: [JimVulkan/mali-panvk](https://github.com/JimVulkan/mali-panvk)
  at `58f2c55854bd48b18df756edb11f187af9cd2fde`, plus
  [Linux DRM port](candidate/0001-linux-drm-port.patch). Missing Linux WSI/loader
  files come from the earlier source at `81acb662a42dc122be7145fbb3360af6ee81391d`;
  [source manifest](candidate/source.json) records all 60 file hashes.
  `candidate/restore-linux-files.py` checks those hashes. Build against the
  prepared glibc sysroot using `scripts/build-debian.py`; the older Alpine
  `scripts/build.sh` does not produce a Debian runtime.
- Latest normal candidate: **r11**, isolated prefix inside Debian
  `/home/user/d3d11-build/prefix-perf-r11`. The r10 compatibility baseline is
  retained at `/home/user/d3d11-build/prefix-jim58f2-r10`. See
  [binary identity](candidate/driver-glibc.json). It includes the native DRM
  enumeration/legacy-param fixes, command-buffer completion and replay fixes,
  safe SIGTERM drain, cached uniform packing, layered rendering, transform
  feedback fixes and native TLS scratch reuse. R8 additionally supplies the
  missing v9 `vkCmdEndRendering2KHR` entrypoint, which previously crashed a CTS
  test by dispatching to a missing function.
- R10 fixes geometry-emulated layer output: preserve layer values until final
  rasterization, include them in the output records, and preprocess the generated
  vertex shader so each JM replay filters the intended layer. The earlier
  eight-slice 3D test rendered slice 0 correctly and failed every other slice;
  r10 passes that case plus 15/15 selected array, volume and cube cases async.
  The 25-test offscreen suite and 29 selected shader/XFB cases also pass async.
  [Layered regression list](cts/lists/d3d11-gs-layered.txt).
- Native scratch reuse removed the observed GPU-VA allocation exhaustion:
  a 32-dispatch test with three re-submissions retained **1 BO / 12 MiB** rather
  than **32 BOs / 384 MiB**, with identical checked values. Legacy GPU VA is
  4 GiB; reported usable heap reserves 768 MiB for driver allocations. This
  allocation comparison is not a game FPS measurement.
- R7 checks passed: 24/24 selected offscreen tests, 29/29 selected GS/tessellation/
  transform-feedback CTS cases, four-size Wayland WSI readback, 36/36 focused
  depth/culling tests, depth-prepass reload/EQUAL, and 8/8 HDR/blend checks.
  R8's buffer-access/multiple-render-target subset passed **24**, with **5
  unsupported** vertex-storage cases and no failures. These subsets do not
  establish conformance. `drawIndirectCount` and
  `vertexPipelineStoresAndAtomics` remain false on this candidate.
- BC texture accuracy is unresolved: BC1 RGB, BC5 UNORM and BC7 UNORM failed
  nine selected graphics/compute/mip cases; BC6H UFLOAT passed three. The fork
  uses lossy transcoding for several BC formats. Captured BC5 data was nonzero;
  these failures were separate from the layered-rendering black-screen bug.
- Disabling unified image layouts did not fix the game. Original Engine.ini
  settings also left the world black after a 90-second post-Continue check.
  A software WineD3D/llvmpipe control hit its eight-minute deadline without a
  conclusive 3D comparison. Enabling audio through a temporary null sink also
  left the picture black. R8 render-target captures contain recognizable room
  and weapon geometry, populated G-buffers and nonzero HDR scene color; the
  final black image was later in the chain. With r10, both the isolated-prefix
  run and installed Steam-wrapper run produced the 3D picture; the latter also
  verified input and the actual installed driver mapping.
  Test clients exited without kernel GPU faults.
- Tests use the separate Mutter session `DISPLAY=:2`, never a phone screenshot.
  `tests/drg-trial.py` snapshots configs/saves, uses temporary low clock limits
  and a 15 FPS cap, enforces the 60 C guard, then archives generated configs and
  restores originals/clocks. Audio amplifiers remain muted. These limits are
  validation controls, not retained performance settings.
- Optional [render-target diagnostic patch](candidate/debug-framebuffer-capture.patch)
  requires copying `tests/panvk-lab-capture.inc` into the source's
  `src/panfrost/vulkan/jm/panvk_lab_capture.inc` before building. It is separate
  from the normal runtime, requires private `DISPLAY=:2`, and captures at most
  96 selected color batches after a trigger file. It waits for completed fragment work and reads existing
  render targets; it adds no GPU commands. Its indexed/depth/depth-reload
  readback checks pass. Do not use this instrumented build for benchmarking.
- Current outcome: validation summary.
- Evidence: candidate runtime logs.
  The earlier musl-only indirect-count implementation remains documented by
  0022 results; it is a
  separate experiment, not a feature implicitly included in the new candidate.

```
vulkaninfo --summary                                  # system ICD
t2s-vulkan vkcube --wsi wayland                       # only PanVK visible to the loader
T2S_VULKAN_DEBUG=1 t2s-vulkan vulkaninfo --summary    # debug build (assertions)
GSK_RENDERER=vulkan gtk4-widget-factory               # GTK4 on Vulkan, per app (see "Soak" before using it)
```

## Install and rollback

Package `pmaports/current/t2s-vulkan` (prebuilt binaries, built from `pkg/libvulkan_panfrost*.so`):

| Package | Files | Remove |
|---|---|---|
| `t2s-vulkan` | `/usr/lib/t2s-vulkan/libvulkan_panfrost.so` (release), `/usr/share/t2s-vulkan/icd.json` (opt-in ICD), `/usr/bin/t2s-vulkan` | `sudo apk del t2s-vulkan t2s-vulkan-icd t2s-vulkan-debug` |
| `t2s-vulkan-icd` | `/usr/share/vulkan/icd.d/t2s_panvk_icd.aarch64.json` (system ICD); post-install/upgrade put `GSK_RENDERER=gl` in `/etc/environment` (pam_env: GDM greeter and user session, from the next login; replaces the lines of r0-r4) and a system Flatpak override `GSK_RENDERER=gl`; pre-deinstall removes both | `sudo apk del t2s-vulkan-icd` (back to opt-in only) |
| `t2s-vulkan-debug` | `/usr/lib/t2s-vulkan/debug/libvulkan_panfrost.so` (debugoptimized), `/usr/share/t2s-vulkan/icd-debug.json` | `sudo apk del t2s-vulkan-debug` |

```
RELEASE=1 scripts/build.sh && scripts/build.sh   # pkg/libvulkan_panfrost.so + pkg/libvulkan_panfrost-debug.so
pkg/make-apk.sh                                  # abuild in the aarch64 build chroot (no sudo) -> pkg/apk/*.apk
pkg/install-apk.sh                               # ICD=0: without t2s-vulkan-icd
```
The apks are signed with the build chroot's own key (`--allow-untrusted` on the phone). `pmbootstrap build` also
works (copy the aport and both .so files to `<aports>/temp/t2s-vulkan`) but needs sudo on the laptop.
If the UI freezes after a Vulkan GPU fault (r22 kernel, see "Known hazard"): `ssh user@172.16.42.1 'sync; sudo reboot -f'`,
then `sudo apk del t2s-vulkan-icd` if the fault came from a program that picked Vulkan up on its own.

Installed on the phone 2026-11-18: see "What is installed on the phone".

## What is installed on the phone (and how to remove it)

| Change | Rollback |
|---|---|
| apk `t2s-vulkan`, `t2s-vulkan-icd`, `t2s-vulkan-debug` 26.3.0_git20261118-r5 (0001-0021; r0 on 2026-11-18 morning; replaced the files of the old `pkg/install-phone.sh`) | see "Install and rollback" |
| `GSK_RENDERER=gl` in `/etc/environment` + `/var/lib/flatpak/overrides/global` (by `t2s-vulkan-icd` r5) | removed by `apk del t2s-vulkan-icd`; per app Vulkan: `GSK_RENDERER=vulkan APP` |
| `apk add vulkan-tools` (vulkaninfo, vkcube, vkcubepp) | `sudo apk del vulkan-tools` |
| `apk add vkmark` | `sudo apk del vkmark` |
| `apk add perf strace` (2026-11-18, profiling) | `sudo apk del perf strace` |
| `apk add gtk4.0-demo gdb` (gtk4-demo, gtk4-widget-factory) | `sudo apk del gtk4.0-demo gdb` |
| test binaries in `/tmp/vk` (tmpfs) | gone at reboot, or `rm -rf /tmp/vk` |

Installed driver: release build of 0001-0021, sha256 `0b1d23882518a9cbd14014fedae6b1a53f5324197f2601ad546fbc2d9b90b19d`,
`driverInfo = Mesa 26.3.0-devel (git-defa54ff52) t2s-vulkan release` (debug build: `... t2s-vulkan debug`,
sha256 `fc4c8f14...`; `driverInfo` still names git-defa54ff52, the hash meson took at configure time), Vulkan 1.3.354, `deviceName = Mali-G78 MC14`. Alpine `mesa-vulkan-panfrost` is not installed
(no v9 support); Mesa GL/GLES packages and `t2s-mesa-g78` untouched.

## Kernel interface (read-only probe, `tools/drm-probe.c`)

- `panfrost` DRM **1.1.0** (20180908). Caps: PRIME 3 (import+export), SYNCOBJ 1, **SYNCOBJ_TIMELINE 0**.
- GET_PARAM 0..39 answer (GPU_PROD_ID 0x9202, REVISION 0x10, SHADER_PRESENT 0xee0cee = 14 cores,
  COHERENCY_FEATURES 0x3). **AFBC_FEATURES, SYSTEM_TIMESTAMP, SYSTEM_TIMESTAMP_FREQUENCY,
  ALLOWED_JM_CTX_PRIORITIES: EINVAL.** Ioctls: SUBMIT, WAIT_BO, CREATE_BO, MMAP_BO, GET_PARAM, GET_BO_OFFSET,
  PERFCNT_*, MADVISE (no SYNC_BO, QUERY_BO_INFO, SET_LABEL_BO, JM_CTX).
- Effects: no timestamp queries (not advertised), host-visible memory is write-combined only (no cached
  types, CPU reads of GPU data are slow), one queue priority. Timeline semaphores are emulated by Mesa.

## Starting points that were tried

1. Alpine `mesa-vulkan-panfrost 26.3.0`: `Unknown gpu_id (0x92020010)`, no device. Upstream builds no v9 PanVK
   (meson arch list 6, 7, 10, 12, 13, 14), even with `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1`.
2. Archived prebuilt (`archive/not-working-2026-11-16/pmaports/current/t2s-vulkan`, funnymdzz/mesa 6598829019 +
   Lock283 v9 JM patches): enumerates, compute, a triangle and vkcube work, but vkCmdDrawIndirect/Indexed and
   dispatch_precomp were empty (indirect draws drew nothing, vkCmdFillBuffer and query copies did nothing,
   vkCmdDispatchIndirect faulted with DATA_INVALID_FAULT), firstVertex/firstIndex/firstInstance were ignored,
   layered rendering and multiview only drew layer 0, debug dumps went to stderr on every draw, and
   re-submitted command buffers faulted.

## Changes (Mesa fork 6598829019 + `patches/`)

| Patch | What |
|---|---|
| 0001 | Baseline: archived Lock283 v9 JM port + t2s (G78 model, AFBC param optional, libpan tessellation stub) |
| 0002 | Remove the unconditional debug dumps (also in shared code: viewport, blend, FBD, RT, BO bind) and debug env switches |
| 0003 | v9 `dispatch_precomp` (COMPUTE_JOB with flat payload): fixes FillBuffer, query reset/copy, DispatchIndirect. Base vertex offset = firstVertex for non-indexed draws |
| 0004 | Indirect draws via a new libpan kernel `panlib_draw_indirect_v9` that patches the MALLOC_VERTEX job, VS sysvals and per-instance attribute offsets on the GPU. multiDrawIndirect (CPU replay, gl_DrawID sysval, maxDrawIndirectCount 65535). Layered rendering and multiview (per-layer replay; FBD internal layer index 0 per single-layer tiler context, the old value faulted). firstInstance for attributes, firstIndex |
| 0005 | Safe re-submission: restore each MALLOC_VERTEX payload before re-issue (the GPU writes into it), and wait for a command buffer's previous submission before re-issuing it (SIMULTANEOUS_USE) |
| 0006 | Comment cleanup |
| 0007 | Draws without a fragment shader (depth-only, vk_meta depth clears) dereferenced NULL: SIGSEGV in 34 CTS tests |
| 0008 | Indirect draws: zero-divisor instance attributes now read element firstInstance (helper gets binding strides): 68 CTS fails fixed |
| 0009 | VK_KHR/EXT_robustness2 with nullDescriptor on v9 (same descriptor model as v10; needed by Zink) |
| 0010 | Null index buffer (nullDescriptor + maintenance6): v9 has no index size field, so read a zero array (direct: indexCount entries; indirect: 64Ki entries, count clamped on the GPU). Without it the GPU faulted |
| 0011 | Performance: keep up to 8 freed, non-exportable VkDeviceMemory BOs (64 MiB total, 32 MiB each, MADVISE DONTNEED while cached) and reuse them for an allocation of the same size and flags (not for zero-initialized or capture/replay allocations). Panfrost zeroes, cache-cleans and GPU-maps every page of a new BO |
| 0012 | Performance: build push uniforms and MALLOC_VERTEX jobs in local memory and copy them once; both read back from write-combined (uncached) memory before (the push-uniform immediate packing, and the 0005 payload copy) |
| 0013 | Performance: one sync-file export per vkQueueSubmit for all done/signal syncobjs instead of one export/import/close per target (no SYNCOBJ_TRANSFER on this kernel). Flushed before a re-issue wait so 0005 stays correct |
| 0014 | The Mali-G78 (product 0x9202, panfrost DRM path) no longer needs `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER` (needed for a system ICD; other v9 GPUs still do). `driverInfo` ends in `t2s-vulkan release` or `t2s-vulkan debug` |
| 0015 | VK_EXT_memory_budget heap usage counted per process (allocations through one VkInstance show in another's budget): `info.device_memory_budget_multi_instance` passes |
| 0016 | r22 exit hazard: before the process goes away (handler for SIGINT/SIGTERM/SIGHUP when left at default, library destructor for exit()), block new submits and wait at most 10 s for every queue's last job, so the kernel never frees the page tables under running jobs (see "Soak"). Not covered: SIGKILL, crashes, _exit() |
| 0017 | v9 JM layered/multiview passes: 3 frame-shader DCDs per layer (layer 1 read past the allocation: fragment fault at VA 0), frame shaders take the layer from the per-layer sysval |
| 0018 | Growable tiler heap: 512 MiB GPU VA reserved, pages allocated on fault (was a fixed 128 MiB heap: OUT_OF_MEMORY job fault on a 1M-point draw) |
| 0019 | v9: gl_ViewIndex (vertex + fragment) and fragment gl_Layer from the per-layer sysval of the replayed draw (was the hardware frame layer, wrong for every view) |
| 0020 | Multiview occlusion queries: every view's query index becomes available (GetQueryPoolResults WAIT timed out, device lost) |
| 0021 | v9 JM: render pass attachments go into the job BO list again (was `PAN_ARCH < 9` only). On 5.4 the BO list is what puts the job fence on a buffer (implicit sync, WSI images have no sync-file import before Linux 6.0): swapchain images had no rendering fence and the compositor showed old frames |

Installed 0001-0021, not implemented / not advertised: geometry, tessellation, transform feedback, drawIndirectCount, timestamps,
sparse. The installed default is the release build (`-O3 -DNDEBUG`, see "Performance"); the debugoptimized build
(assertions) is in `t2s-vulkan-debug`.

## Verified on the phone (2026-11-17, kernel r22, GNOME Mobile 48, vulkan-loader 1.4.360)

- `vulkaninfo`: Mali-G78 MC14, 164 device extensions, conformanceVersion 0.0.0.0.
- `tests/t2svk-test`: **23/23 pass** (pixel or value comparison on the CPU): compute, dispatch_indirect (incl.
  zero-size), transfer (fill/update/copy), clear_image, draw_first_vertex, vertex_index, draw_indexed, instanced,
  instanced_offset, draw_indirect, draw_indexed_indirect (incl. empty commands), instanced_indirect,
  multi_draw_indirect (gl_DrawID), layered, multiview (3 views), clear_attachments_layered, many_draws
  (20000 direct + 20000 indirect in one pass), resubmit, simultaneous (SIMULTANEOUS_USE round robin), depth,
  occlusion (vkGetQueryPoolResults and vkCmdCopyQueryPoolResults), texture, blit.
- `tests/t2svk-wsi` (Wayland, GNOME session): swapchain recreated at 360x640, 1080x1200, 720x400, 1080x2400
  (oldSwapchain), 120 FIFO frames each, every swapchain image read back and checked: PASS, 8.3 ms per frame
  (120 Hz compositor).
- `vkcube --wsi wayland` and `vkcubepp`: 600 frames, FIFO and MAILBOX, no errors (IMMEDIATE is not offered by
  the surface). Visual output was not checked by me (no screenshots by rule).
- vkmark 2025.01 (wayland, 720x1200, mailbox), all 7 scenes, no GPU faults: vertex 2938, texture 3612,
  shading 2968, effect2d 1449/1370, desktop 2992, cube 3848, clear 4693 FPS. Both runs were stopped by the
  60 C G3D guard (uncapped rendering heats the GPU from 36 to 60 C in about 20 s).
- `dmesg`: no panfrost faults in any of the runs above (final code; vkmark run 1 used build 96327c7, which
  differs from the installed 631bd28 only in comments).
- Advertised: multiDrawIndirect true (maxDrawIndirectCount 65535), drawIndirectFirstInstance true, multiview
  true, geometryShader/tessellationShader false, timestampComputeAndGraphics false.

## CTS subset (2026-11-18, VK-GL-CTS vulkan-cts-1.4.7.1, final build 0001-0010)

deqp-vk cross-built on the host (`cts/build.sh`: clang + the Alpine chroot as sysroot, no qemu), copied to tmpfs
(`cts/push-phone.sh`), run per batch with `cts/cts-run.sh NAME` on the phone: PANVK_DEBUG=sync, G3D guard 60 C
(pause until < 45 C), resume after crashes, stop at the first panfrost fault. Lists: `cts/lists/` (from the
vk-default mustpass), results: `logs/2026-11-18-cts/*.results`.

| Batch | Tests | Pass | Fail | NotSupported | Notes |
|---|---|---|---|---|---|
| b01 api.smoke | 8 | 8 | 0 | 0 | |
| b02 info + api.info (vulkan, format_properties, profiles, ...) | 253 | 248 | 1 | 4 | device_memory_budget_multi_instance |
| b03 api.object_management.single + device_init | 49 | 49 | 0 | 0 | |
| b04 memory allocation/requirements/binding/pipeline_barrier/zero_init | 1295 | 880 | 0 | 396 | first 632 on build 0006; 1 GPU fault (below), 18 other *1048576 graphics/all cases skipped |
| b05 memory.mapping (1/8 sample) | 559 | 559 | 0 | 0 | |
| b06 api.buffer | 3076 | 1030 | 0 | 2046 | |
| b07 image store/load_store 2d, image_size, copy buffer<->image, clear_color_image 2d | 2876 | 1889 | 0 | 987 | |
| b08 compute.pipeline basic/indirect_dispatch/builtin_var/zero_init_wg_mem | 774 | 692 | 0 | 82 | |
| b09 draw.renderpass simple/basic/indexed/indirect/scissor/clears/viewport | 1140 | 720 | 0 | 420 | before 0007: 34 crashes; before 0010: null index buffer fault |
| b10 draw.renderpass.instanced (multiview variants excluded) | 916 | 792 | 0 | 124 | before 0008: 68 fails; 100 multiview variants not run |
| robustness2 null_descriptor (2 samples, compute + vert/frag) | 474 | 208 | 0 | 266 | after 0009 |

Failures and faults found here, all fixed by 0015-0020 (2026-11-18 evening, `logs/2026-11-18-cts/*-rel20.results`):
1. `info.device_memory_budget_multi_instance` (budget per physical device): 0015, both budget tests pass.
2. Tiler heap OUT_OF_MEMORY on `memory.pipeline_barrier.graphics.host_write_index_buffer.1048576`: 0018; all 18
   `memory.pipeline_barrier.*graphics*.1048576` cases pass, no fault (`t10-tiler-heap`).
3. `draw.renderpass.instanced.*multiview` fragment fault at VA 0 (0017), then wrong layer-1 preload (0017) and wrong
   gl_ViewIndex (0019): all 100 cases 72 Pass / 28 NotSupported (`t07-mv-all`). A 1-in-10 sample of `dEQP-VK.multiview`
   (`t08`) 19 Pass / 10 NS after 0019 and 0020 (5 fails were gl_ViewIndex, one DeviceLost was the query timeout),
   all 48 `multiview.*queries*` without timestamps pass (`t09`).
Final build 0001-0020: smoke 828 Pass / 149 NS / 0 Fail, sync-basic 21 / 5, `t2svk-test` 23/23, `t2svk-wsi` PASS.
`cts/cts-run.sh` now resumes after a DeviceLost abort and records DeviceLost as a status; `RUNDIR=`/`WL=` select the session.
Every fault seen during the CTS runs (4 before the fixes, all single-slot) recovered.

## Real apps (2026-11-18)

- GTK4 4.24 `GSK_RENDERER=vulkan` (under `t2s-vulkan`): gtk4-widget-factory, gtk4-demo fishbowl, kgx and nautilus
  start and render with GskVulkanRenderer (dmabuf, ycbcr, timeline semaphores enabled), no GPU faults. Nautilus logs
  `VK_ERROR_OUT_OF_POOL_MEMORY` from panvk_vX_descriptor_set.c: GTK's debug callback printing Mesa's error log when a
  descriptor pool is full; GTK then allocates another pool (normal behaviour).
  Offscreen `gtk4-rendernode-tool` on `tests/gsk-bench.node` (1080x2400, 120 cards with shadows, gradients, borders,
  text, a blur): Vulkan and GL outputs identical (0 pixels differ at 1% fuzz). Benchmark, 20 runs incl. download:
  GL (Panfrost) median ~0.07 s (0.046-0.24), Vulkan median ~0.086 s (0.050-0.24): Vulkan ~20% slower, both noisy
  (CPU-bound, 120 Hz compositor running).
  With fixed frequencies and the release build 0001-0013 Vulkan matches GL on this benchmark (see "Performance").
- Zink (`MESA_LOADER_DRIVER_OVERRIDE=zink`, Mesa 26.3 system zink_dri.so): before 0009 it refused to load
  ("requires the nullDescriptor feature of KHR/EXT robustness2"). Now: `eglinfo` reports
  "zink Vulkan 1.3(Mali-G78 MC14 (MESA_PANVK))" with **OpenGL 2.1 / OpenGL ES 2.0 only** (no transform feedback on
  v9, which GL 3.0 / ES 3.0 need). es2gears_wayland (300x300, vblank_mode=0): Zink 600-740 FPS vs Panfrost GL
  1140-2090 FPS. GTK4 cannot use Zink for its GL renderer (needs ES 3.0 / GL 3.3: "No EGL configuration available")
  and falls back to its Vulkan renderer.

Not verified: Xwayland/X11 WSI, Flatpak (ICD not visible in the sandbox), Waydroid, games, long runs, suspend/resume.

## Soak (2026-11-18, `tests/soak.sh`, logs `logs/2026-11-18-soak*/`)

`tests/soak.sh` runs each app under `tests/guarded-run.sh` (60 C guard, SIGINT then SIGTERM, never SIGKILL, stop at
the first GPU fault) and after each step checks dmesg and that the compositor answers on D-Bus.

1. Release 0001-0013, real GNOME session, `GSK_RENDERER=vulkan`, Waydroid running (~20 Android processes, 1.6 GB
   swap in use, panfrost shrinker purging): gtk4-widget-factory 5 min, gtk4-demo fishbowl 5 min, listview_clocks 3 min:
   clean. **gtk4-demo iconscroll faulted after ~3 min**: `Unhandled Page fault ... VA 0x12A0BAE0`
   (TRANSLATION_FAULT_LEVEL3, READ) on every following job, AS0 and AS1, then 679 fault lines and 500 ms job timeouts,
   ending in a js0 + js1 timeout in the same 30 us. gnome-shell stayed responsive, but the exiting gtk4-demo stayed in
   D state in `drm_sched_entity_kill_jobs` (lost fence) holding the DRM global mutex, so any new DRM open would block:
   recovered with `sync; sudo reboot -f` (`iconscroll-fault-*.log`, `-stuck.txt`). The faulting VA falls inside a
   16 KiB slab allocated at device creation (h=9, VA 0x12a09000 in a later run of the same app with BO logging,
   `diag-bolog.diff`), i.e. a device mempool BO (shader code or shader/view descriptors) lost its GPU mapping while
   still in use. **Root cause not found.** Not reproduced in 20 min of iconscroll with BO logging under
   `PANVK_DEBUG=sync` in a headless mutter, with and without a tmpfs memory hog; Waydroid could not be started in the
   headless session, and the real session needs the user to log in. Kernel madvise/purge, the 0011 BO cache, 0013 and
   the mempool refcounting were read and look correct.
2. Release 0001-0014 (installed build), headless mutter (`tests/headless-session.sh`): Zink glmark2-es2 720x1200
   5 min (score 1192), vkcube 10 min, vkcubepp 5 min, vkmark FIFO all scenes: no fault, compositor responsive.
   es2gears_wayland segfaults at start in the headless mutter on Panfrost GL too (not a driver issue).
3. Release 0001-0014: `t2svk-test` 23/23 (opt-in and system ICD), `t2svk-wsi` PASS (4 sizes, 0 readback errors),
   CTS `s01-perf-smoke` 828 Pass / 149 NotSupported / 0 Fail and `s02-sync-basic` 21 Pass / 5 NotSupported (identical
   to rel3, `logs/2026-11-18-cts/cts-*-rel14.results`), no GPU fault.

4. **Root cause of the iconscroll fault (2026-11-18 evening, `logs/2026-11-18-iconscroll-rootcause/`).** The fault
   happened at the step's stop (`stop=time` after 180 s), not during rendering: on r22, `panfrost_postclose()` frees
   the process' page tables and drops the mappings of closed GEM handles as soon as the scheduler entities are drained,
   while the last jobs still run, so they fault (TRANSLATION_FAULT, one 500 ms timeout each), and with two slots
   timing out together the fence is lost (D state in `drm_sched_entity_fini`, gnome-shell blocked in a syncobj wait).
   Reproduced on demand: every SIGTERM stop of a 60 s iconscroll faulted once; with the installed 0001-0014 build one
   stop froze the compositor (`installed-0014-exit-deadlock.txt`, one `sync; reboot -f`), one earlier stop panicked
   the kernel in the timeout path (`0015b-panic-*.txt`). GTK iconscroll makes it likely because it queues up to
   ~400 jobs at once. Fixes: kernel `panfrost-mmu-ctx-refcount.patch` (r23, built, not flashed) and PanVK 0016 (drain
   the queues before the process dies). With 0016: 5/5 headless and 6/6 real-session stops clean.
   A first attempt (listing every BO in every submit so queued jobs keep their mappings) was dropped: the 5.4 kernel
   scans one implicit fence per listed BO per dependency (quadratic) and attaches a fence to each, so GTK iconscroll
   fell to <1 fps (558 BOs per submit, `pan_js` 75% in `panfrost_job_dependency`). Without it: iconscroll 20-23 fps on
   Vulkan vs 14-15 fps on GL in the real session.
5. **Final soak, release 0001-0020, real GNOME session, Waydroid running + 1.5 GB tmpfs hog (swap up to 2.2 GB)**,
   `logs/2026-11-18-soak-final/soak.log`, 76 min: all 20 steps (13 GTK4-on-Vulkan apps incl. iconscroll, kgx, nautilus;
   Zink es2gears and glmark2; vkcube, vkcubepp, vkmark FIFO; widget-factory again), each stopped by SIGINT/SIGTERM,
   compositor answered after every step, **0 panfrost faults or timeouts**. The 60 C guard stopped kgx and glmark2.

6. **r23 + GTK default (2026-11-18 night).** r23 flashed (`kernels/r23/README.md`: `kill -9` with queued jobs recovers).
   GL vs Vulkan in the real session (Waydroid running), frames/s from `wl_surface.attach`, 12 s per run, 2-3 runs:
   iconscroll GL 13-14 / VK 20-23, textscroll 33-35 / 64-68, fishbowl 67-80 / 44-87 (adapts its load, noisy),
   path_walk 9-10 / 8-10 (VK 93% CPU vs 66%), static demos equal. One fault burst (1 job, 1 timeout, recovered) during
   the first round could not be tied to a step; 15 later steps clean. GTK 4.24 does not pick Vulkan on its own here:
   it only does when the Vulkan driver offers a non-linear dmabuf modifier (`gdk_vulkan_init_dmabuf`), PanVK offers
   linear only ("Not using Vulkan: no dmabuf support"), so the `ngl` pin was never what kept GTK on GL.
   `t2s-vulkan-icd` r3 sets `GSK_RENDERER=vulkan` instead.

7. **Stale frames and the revert (2026-11-18 late night).** On Vulkan, GNOME Software jumped back to older frames
   while scrolling (fine on GL). Cause: on v9 the attachment BOs were never in the JM job BO list, so the 5.4 kernel
   never put the rendering fence on the swapchain dma-buf and gnome-shell sampled images before the GPU wrote them
   (fixed by 0021; confirmed by the user on a first version of the fix). A first fix that listed all WSI images in
   every batch, and one that listed them in the last batch only, were dropped (gnome-shell's GL reads are exclusive
   fences on 5.4, so every job waited for the compositor). With 0021, GL vs Vulkan in the real session (fps):
   iconscroll 13 / 7, path_walk 10 / 7, textscroll 37 / 38, fishbowl 57 / 94. The earlier Vulkan numbers (iconscroll
   20-25) were partly frames presented before they were rendered. GTK4 back on GL (`t2s-vulkan-icd` r5). Flatpak apps:
   their runtime has no G78 Vulkan driver, so with the host variable they used lavapipe (CPU); the Flatpak override
   keeps them on GL. Regression on 0001-0021: `t2svk-test` 23/23, `t2svk-wsi` PASS, CTS smoke 828/149/0, sync-basic
   21/5 (`logs/2026-11-18-cts/*-rel21.results`), no GPU fault.

Decision: system ICD yes, GTK4 on GL (see 7). GTK 4.24 prefers Vulkan on Wayland whenever a Vulkan device
with dmabuf support exists (`gdk_wayland_display` sets prefer_vulkan), so the system ICD alone would move every GTK4
app (and the GTK4 processes of the GDM greeter) to PanVK, the workload that faulted above. With `GSK_RENDERER=ngl` the
remaining automatic Vulkan users on the phone are gnome-remote-desktop (only when a remote client connects) and the
GStreamer vulkan elements (only when requested); everything else (vkcube, vkmark, Zink, games) asks for Vulkan
explicitly, which is the same exposure as the `t2s-vulkan` wrapper. A fault in such a program can still freeze DRM on
r22 (two-slot timeout); fallback: `sudo apk del t2s-vulkan-icd`.
What still blocks the default on r22: 0016 cannot run when a client is SIGKILLed (OOM killer, logout timeout) or
crashes with jobs queued, and that is the exit that froze the compositor. Switch after r23 is flashed and its test 3-5
(`kernels/r23/README.md`) passed: remove `GSK_RENDERER=ngl` from `/etc/environment` (or drop the line from
`t2s-vulkan-icd.post-install` and rebuild the apks).

## Performance (2026-11-18, release build 0001-0013 vs Panfrost GL)

Builds compared (all in tmpfs on the phone, nothing installed): `dbg010` = installed driver (debugoptimized, 0001-0010),
`rel0` = release build of 0001-0010, `rel3` = release build of 0001-0013 (sha256 of the stripped
`pkg/libvulkan_panfrost.so`: `e0015122...`; `/tmp/vk/dev` holds the same build with symbols, `a9f1d2f3...`).
Release = `-Dbuildtype=release -Db_ndebug=true` + `-g -fno-omit-frame-pointer` (stripped for install); Mesa's
meson refuses LTO. Logs: `logs/2026-11-18-perf/`.

GTK4 GSK benchmark (`tests/gsk-bench.sh`, `gtk4-rendernode-tool benchmark` on `tests/gsk-bench.node`, 1080x2400,
40 runs each, seconds per frame, median (min)). "pinned" = GPU, MIF and big-core minimum frequency set to maximum
during the run (`PIN=1`, restored after): without it DVFS makes medians swing by 30% between identical runs.

| | GL | VK dbg010 | VK rel0 | VK rel3 |
|---|---|---|---|---|
| pinned, with download | 0.045 (0.043) | 0.050 (0.048) | 0.051 (0.048) | **0.046 (0.043)** |
| pinned, `--no-download` | 0.024 (0.023) | 0.028 (0.026) | 0.029 (0.026) | **0.024 (0.022)** |
| default DVFS, with download | 0.062 (0.043) | 0.068 (0.049) | 0.063 (0.049) | 0.063 (0.044) |
| default DVFS, `--no-download` | 0.033 (0.025) | 0.038 (0.027) | 0.045 (0.031) | 0.036 (0.023) |

es2gears_wayland 300x300 (`tests/gears-pinned.sh`, pinned, vblank_mode=0, FPS from an eglSwapBuffers uprobe,
3 alternating rounds): Panfrost GL 4590-4649 FPS; Zink on rel0 1757-2055 (median 1872); Zink on rel3 2137-2233
(median 2180, **+16%**). Default DVFS (`tests/fps-bench.sh`, 2 rounds): Zink rel0 668-677, rel3 730-755 FPS; GL
1271-2263 FPS (too noisy to compare). vkmark 720x1200 score: rel0 2840/3005, rel3 3025/3082 (thermal guard stops
it during effect2d or desktop, so only partly comparable); glmark2-es2 same size 1398-1522 (different scenes, not
a like-for-like comparison). vkcube mailbox ~2800-3550 FPS for both builds (noise). vkgears is not usable: on GNOME
Mobile it blocks in its Wayland event loop and never presents.

Where the time went (`perf` 7.3 on the phone, `tools/gpu-busy.py` from dma_fence tracepoints):
1. With download, both APIs spend ~32-43 ms of a frame in `memcpy` reading the 10 MB result from write-combined
   memory (this kernel has no cached BOs). Same for GL and Vulkan.
2. Without download, Vulkan used ~15.5 ms CPU per frame vs ~12 ms for GL (`perf stat` task-clock): 2 ms in
   `prepare_push_uniforms` reading back write-combined memory (fixed by 0012), and ~3 ms more kernel time than GL in
   BO creation/destruction (page zeroing, `__clean_dcache_area_poc`, shmem) for the 3 VkDeviceMemory objects GTK
   allocates and frees every frame (2 of them fixed by 0011; the render target is exported as a dma-buf every
   frame, so it is not cached, and GL does not cache its exported BO either). Driver user time per frame after
   0011-0012: ~0.6 ms (was ~2.7 ms).
3. GPU time per frame (pinned, `--no-download`, `tests/gpu-trace.sh`): Vulkan fragment 9.9 ms vs GL 7.9 ms, vertex
   /tiler 5.9 ms vs 6.9 ms; total 15.8 vs 14.7 ms. AFBC is not the cause (`PANVK_DEBUG=no_afbc` and
   `PAN_MESA_DEBUG=noafbc` change neither). Not investigated further (GSK's Vulkan and GL renderers use different
   shaders and passes).
4. Zink es2gears: ~16% of the process CPU is in the driver, ~20% in `panvk_v9_gpu_queue_submit` including its
   ioctls (SUBMIT wakes the scheduler thread; sync file export/import). 0013 removed 6 of ~24 driver syscalls per
   frame. The rest of the gap to GL is Zink itself (thread hand-off futexes ~30% of CPU, Wayland flush).

Correctness of rel3: `t2svk-test` 23/23, `t2svk-wsi` PASS (4 sizes, readback errors 0), CTS smoke
`cts/lists/s01-perf-smoke.txt` (977 tests: smoke, zero_initialize_device_memory 1/4, memory.allocation basic+random,
binding, mapping 1/3, draw.renderpass 1/4, instanced 1/8) 828 Pass / 149 NotSupported / 0 Fail, identical to the
installed dbg010 build; `s02-sync-basic.txt` (26) 21 Pass / 5 NotSupported, identical. A first version of 0011
freed a BO before reading its size on eviction (4 crashes in `memory.allocation.basic.*.count_4000`,
`cts-s01-rel1-cache-uaf.results`); fixed before rel2. No panfrost fault or timeout in dmesg during any run.

Not done: 0005's wait was left as is: it only runs when a batch is re-issued (one SYNCOBJ_WAIT on an already
signalled syncobj when the application synchronised correctly); dropping it for non-SIMULTANEOUS_USE command
buffers would save one ioctl per re-submit but re-introduce the in-flight rewrite fault (Known hazard) for
applications that get this wrong. Tiler heap sizing, descriptor and pipeline caching: no measurable cost in the
profiles above.

## Known hazard (kernel 5.4)

During development an intermediate build re-wrote job descriptors of a still-running command buffer (fixed in
0005). The resulting fault storm made two job slots time out in the same millisecond, the 5.4 panfrost timeout
handler lost a fence, and gnome-shell froze waiting on it; killing a GPU client in that state also blocks in
`drm_sched_entity_kill_jobs` while holding the DRM global mutex. Both times only a reboot recovered
(`logs/2026-11-17-vkmark-*.log`). Single-slot faults (4 during the CTS run) recover fine; the hazard is two slots
timing out together, or SIGKILL. Stop Vulkan tests with SIGINT or SIGTERM, never SIGKILL (background jobs of a
non-interactive sh ignore SIGINT, so `tests/guarded-run.sh` sends SIGTERM 3 s after SIGINT), and if the UI freezes
run `sync` then `sudo reboot -f` over ssh.
2026-11-18: the same lost-fence state again after the GTK iconscroll fault of the 0001-0013 release build (see
"Soak"): the client had exited on SIGTERM with queued jobs, so even SIGTERM does not avoid it once a fence is lost.
Kernel fix built into r23 (`kernels/r23`, not flashed), together with `panfrost-mmu-ctx-refcount.patch` (exit with queued jobs, see "Soak" 4): `kernels/r22/patches/panfrost-job-timeout-backport.patch`
(upstream 1a11a88cfd9a, a17d609e3e21, 5bc5cc2819c2: each timed-out queue stops itself so the bad job is not lost,
reset on a work item) and `drm-sched-async-entity-kill.patch` (kill path of upstream 2fdb8a8f07c2: no uninterruptible
dependency wait in drm_release). Root cause, compile check and r23 test plan: `kernels/r22/README.md`.

## Build

```
scripts/setup-chroot.sh    # one time: aarch64 Alpine edge chroot + Mesa checkout (qemu-user binfmt needed)
scripts/build.sh           # applies patches/ if needed, builds, copies the stripped driver to pkg/
                           # RELEASE=1: release build in build-rel -> pkg/libvulkan_panfrost.so
                           # default: debugoptimized in build -> pkg/libvulkan_panfrost-debug.so
pkg/make-apk.sh            # t2s-vulkan apks (see "Install and rollback"); pkg/install-apk.sh installs them
pkg/install-phone.sh       # old opt-in install without apk (superseded; do not mix with the apk)
tests/build.sh             # builds t2svk-test and t2svk-wsi (needs glslc on the host for shader changes)
```
`pkg/*.so` are local build outputs; `pkg/make-apk.sh` copies them into the aport (`pmaports/current/t2s-vulkan`, where
both .so files are tracked). The release build is reproducible: rebuilding build-rel gives the same sha256.
Test runs: copy `tests/*.aarch64` to `/tmp/vk/` on the phone, then `tests/run-phone.sh [test...]`;
GUI/benchmark runs with the 60 C guard: `tests/guarded-run.sh SECONDS COMMAND...` (`WL=wayland-t2s RUNDIR=/tmp/t2s-run`
with `tests/headless-session.sh` when nobody is logged in); app soak: `tests/soak.sh` (`STEPS=` regex).
Development loop: `scripts/push-dev.sh` puts a build in `/tmp/vk/dev` (ICD `/tmp/vk/dev/icd.json`; `DEST=` for another
directory, `RELEASE=1` for build-rel; symbols are kept for perf).
Benchmarks: `tests/gsk-bench.sh`, `tests/gears-pinned.sh`, `tests/fps-bench.sh`, `tests/gpu-trace.sh` (see "Performance").

Host build notes: `qemu-user-static` is no longer installed on the laptop; `~/.cache/s21plus-vkbuild/ch.sh` (and
`scripts/setup-chroot.sh`) now register the chroot's own qemu copy in a private binfmt_misc instance of an
unprivileged user+mount namespace when no host handler exists (Linux 6.7+, no root needed).

## Next steps

1. Why GTK's Vulkan renderer loses to GL with correct implicit sync (iconscroll 7 vs 13 fps): per-job cross-slot
   dependency hops (~2.7 ms each in the real session) and the exclusive-only fences of the 5.4 kernel are the suspects.
2. Non-linear (AFBC / u-interleaved) dmabuf modifiers in PanVK (GTK only auto-picks Vulkan with one).
2. More CTS groups: synchronization, pipeline, renderpass, wsi.wayland, full multiview (after r23).
3. Transform feedback on v9 (would lift Zink to GL 3.x / ES 3.0 and let GTK use it).
4. Why GSK's Vulkan fragment jobs take ~25% more GPU time than its GL ones (see "Performance").
