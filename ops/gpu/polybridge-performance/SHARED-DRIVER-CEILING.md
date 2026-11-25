# Shared driver performance research - 2026-11-20

- Target: improvements applicable to Unreal as well as Unity. Game-specific quality
  reductions and Unity-only backend flags are diagnostic controls, not shared fixes.
- Result: **texture/memory traffic and render-pass efficiency are the strongest
  measured leads**. A VSync override did not establish a gain. No Unreal speedup or
  theoretical maximum FPS is established.
- Only Poly Bridge 2 is installed. The user intends to install an Unreal title later.
  Its graphics API and workload must be checked before claiming compatibility or gain.

## Controlled pacing check

- Original Debian Mesa 26.1.6-1 Panfrost, ARM64 Proton 11 / WineD3D, server-side Wine
  synchronization, overlay disabled, identical `fps,cpu` HUD, CPU affinity 0-6.
- Fixed saved bridge in 1-01 Ten Meter Simple Bridge, build mode. Pixel checks reject
  the menu/modal; both captures matched the existing verified baseline.
- Private Mutter/Xwayland display at 1280x720 and 120 Hz. **Physical phone screen
  remained On**. These are GLX submissions, not physical panel FPS.
- Shadows Very High, anti-aliasing Extreme, replays off. No graphics-quality A/B.
  The override changes Mesa's pacing behavior without changing the saved VSync setting.
- Six-second trace windows, 168 entries and 167 paired swap calls per case. Maximum
  GPU temperature 52 C in both; no clock/thermal limits were raised. Cases were not
  randomized or repeated, so small differences cannot be called improvements.

| Case | Submissions/s | Median frame interval | p95 interval | Median swap |
|---|---:|---:|---:|---:|
| Default pacing, saved VSync on | 28.016 | 35.920 ms | 39.675 ms | 23.615 ms |
| `vblank_mode=0` | 28.024 | 35.787 ms | 38.985 ms | 23.593 ms |

- Conclusion: this workload is not substantially limited by waiting for the refresh
  interval. Shortening or relocating the swap wait alone is not a demonstrated FPS fix.
- These results cannot be compared directly with the earlier hot 2400x1080 screen-on
  observation, or with the earlier 720p Medium/Default physics run.

## Actual G78 counters

- A root-only helper sampled the existing Panfrost performance-counter ioctls for
  approximately two seconds in the same high-quality scene with pacing disabled.
  Four half-second dumps were collected; the first warmup dump is excluded below.
- The documented `unstable_ioctls` instrumentation switch was temporarily enabled,
  then restored from `N` to `N` in `finally`; the counter session and FD were closed.
  Permissions, boot configuration, cooling limits, and clocks were unchanged.
- Raw layout matches the **prepared 5.4 kernel**, including sparse shader IDs:
  shader mask `0xee0cee`, 14 physical cores across 24 possible IDs, 4 memory-system
  blocks, 7,680-byte dump. A contiguous 14-core layout would be incorrect.

| Derived observation | Mean | Denominator / limitation |
|---|---:|---|
| GPU queue busy estimate | 90.61% | `GPU_ACTIVE / (wall seconds * reported 858 MHz)`; not ALU utilization |
| Cores with fragment activity | 14/14 | All implemented cores have nonzero work |
| Texture read beats requiring an L2 miss | 88.72% | `sum(BEATS_RD_TEX_EXT) / sum(BEATS_RD_TEX)` |
| Texture-filter waiting for fetched data | 66.22% | `sum(TEX_TFCH_STARVED_PENDING_DATA_FETCH) / sum(SHADER_CORE_ACTIVE)` |
| FMA pipe activity | 5.60% | `sum(EXEC_INSTR_FMA) / sum(EXEC_CORE_ACTIVE)` |
| External write-bus stalls | 25.68% | Sum across memory blocks / 4 / `GPU_ACTIVE` |
| External read-bus stalls | 0.54% | Same normalization |

- Counter groups have different denominators; they are not components to add. Shader
  and top-level clock domains can differ, so shader cycles were not divided by the
  reported top-level frequency to claim shader utilization.
- Inference: texture-data availability and memory traffic are worth investigating
  before arithmetic throughput or CPU scheduling. This does not prove a memory
  controller defect, a cache-coherency defect, or a particular optimization's gain.
- A busy queue includes memory stalls. Low FMA activity is not equivalent to spare
  frame throughput. It cannot be converted into a promised FPS multiplier.
- The counter session is short and instrumented; counter dumping performs cache
  maintenance. It is separate from the uninstrumented comparison above.
- Definitions and formulas: [Arm Mali-G78 counter reference](https://arm-software.github.io/libGPUCounters/mali-g78_counter_reference.html).
  Instrumentation switch: [Mesa Panfrost profiling instructions](https://docs.mesa3d.org/perfetto.html#panfrost).

## Configuration hypotheses checked

- A temporary matching-r23 module took a read-only MMIO snapshot while holding the
  existing driver's runtime-PM reference. It wrote no GPU/cache-hint registers and
  was immediately unloaded. It was never placed in `/lib/modules` or boot autoload.

| Register | Value | Interpretation |
|---|---|---|
| Shader present / ready | `0xee0cee` / `0xee0cee` | All 14 cores powered/ready; counters independently show work on all 14 |
| G3D coherency configuration | `0x3` | Matches Samsung backend value |
| ARUSER hints | `0xffffffff` | Matches Samsung backend value |
| AWUSER hints | `0x3fffff` | Matches Samsung backend value |
| USER_REG4 | `0xfff` | Matches the upper write-hint bits of Samsung's `0x3ffffffff` value |
| GPU L2/MMU transaction-limit register | `0x0` | Read/write restriction bits are clear |

- Exact comparison source: prepared r23 `drivers/gpu/arm/exynos/backend/gpexbe_llc_coherency.c`.
  Core readiness/transaction configuration: `drivers/gpu/drm/panfrost/panfrost_gpu.c`.
- Missing cores, absent stock routing hints, or these transaction-limit bits are not
  supported explanations for the slow scene. The earlier allocation-only LLC test
  also established no gain; no new cache allocation or routing writes were attempted.
- The local Mesa model entry for G78 uses the same rates/tilebuffer values as the
  G57 alias. Adding the correct model/counter name improves maintainability and
  profiling; it is not by itself evidence of higher rendering throughput.

## Generic flush / rendering leads

- A separate three-second `PAN_DEBUG=perf`, `WINEDEBUG=-all,+d3d_perf` diagnostic
  produced 482 `Blit` all-batch flush warnings, 321 `Gallium flush` warnings and 80
  FBO state-change warnings. It also logged Wine's two-frame latency-limit waits.
- No multiple-context `glFinish` warning was found in that three-second segment.
- These counts identify investigation points, not redundant operations: texture
  dependencies, resolves and framebuffer hazards may require the flushes. The
  diagnostic logging run is not a performance benchmark.
- The local Mesa blitter explicitly preserves special v9 feedback-loop flushes.
  Removing them or disabling GPU fences without dependency/correctness work is not
  a valid optimization. The memory-barrier path also flushes all batches.
- Next meaningful shared GL work: capture representative render targets/resources,
  determine which blits/resolves and tile reload/stores are necessary, then test
  resource-scoped batching or compression changes with rendering correctness checks.
- `noafbc` and `forcepack` options exist in the installed library. The `noafbc` case
  was launched but **not measured** before testing stopped. No claim is made that
  AFBC is disabled, that forcing packing helps, or that the negative control passed.

## Unreal graphics-path requirements

| Path | Work required before a shared gain can be claimed |
|---|---|
| Windows D3D11 through WineD3D | Validate the title's feature level and shaders; profile generic batching, resolves and memory traffic |
| Windows D3D11 through DXVK | Build the patched v9 JM PanVK for Debian glibc, check the selected DXVK release's actual required features, validate rendering and synchronization, then compare |
| Windows D3D12 / VKD3D-Proton | Separate Vulkan feature-profile and correctness work; D3D11 success is not validation |
| Native Linux Vulkan | Same PanVK feature/synchronization work plus the application's CPU architecture/runtime |

- Upstream lists Valhall v9 GL support, without an upstream v9 Vulkan implementation
  in its supported table: [Mesa Panfrost support](https://docs.mesa3d.org/drivers/panfrost.html).
  This project has a separate experimental v9 JM PanVK port; its existing installed
  binary is Alpine musl, not the Debian glibc Steam deliverable.
- The project port documents missing geometry, tessellation, transform feedback and
  indirect-count support, alongside a kernel fence/lifetime hazard. These must be
  treated as compatibility/correctness work, not hidden by version strings.
- Current DXVK 3.x requires Vulkan 1.4 plus specified features including transform
  feedback. An older release's lower Vulkan version requirement does not establish
  support for its other requirements or for a particular Unreal shader path.
  [DXVK requirements](https://github.com/doitsujin/dxvk/wiki/Driver-support).
- The local newer Mesa `u_trace` initialization is gated on architecture >=10, while
  this GPU is v9. The generic u_trace documentation alone does not establish that
  render-stage tracing will run here. Kernel traces and the tested raw-counter tool
  are the available evidence in this session.

## Why there is no single theoretical FPS result

- FPS depends on the scene, API, resolution, quality, CPU work, memory traffic and
  temperature. Peak arithmetic operations/second cannot determine game FPS.
- Useful bound for a fixed workload: `FPS <= min(CPU submission ceiling, memory
  bandwidth / bytes per frame, GPU execution throughput / work per frame)`.
  Visible unique frames also cannot exceed the selected display refresh rate.
- Applying that bound numerically requires matched per-frame work/traffic and
  sustainable measured throughput. Those measurements are incomplete; the numeric
  maximum is **UNKNOWN**. A 120 Hz panel is not proof that a game can render at 120 FPS.
- Highest-priority transferable work is reducing avoidable resource traffic and
  render-pass/resolve overhead, plus completing the Vulkan path needed by the
  selected Unreal API. There is no newly validated engine-wide FPS improvement yet.

## Failure, stop and restoration

- A native Alpine `vulkaninfo` capability query printed partial device information,
  then exited with SIGSEGV (`-11`) after X11 authorization failures. The query set
  the private display but omitted its XAUTHORITY. The exact cause of the SIGSEGV is
  unconfirmed; the run is not Vulkan compatibility validation.
- Further GPU experiments stopped. The AFBC comparison and any DXVK/Unreal execution
  remain unperformed. No fallback driver was installed or selected.
- Private game/prefix clients exited normally, the temporary compositor and guard
  stopped, and temporary swap probes were removed. No GPU client was SIGKILLed.
- Original game profile and `user.reg` were restored byte-for-byte against their
  pre-test hashes. Current user settings remain 2400x1080, fullscreen, Very High /
  Extreme, VSync on, replays off. Physical display remains On; Steam remains available.
- Counter ioctl switch is back to `N`, the readout module is unloaded, GPU maximum
  remains 858 MHz. Checked kernel-log tail contained no GPU fault/timeout/OOM line;
  it contained Panfrost shrinker messages. This is not a sustained stability test.
- Initial setup also encountered the previously cleaned-up private environment file
  and a root-only parameter read; the environment was recreated for the new lab and
  the parameter was read with existing sudo access. Neither changed system policy.

## Evidence and tools

- Evidence: shared-driver-ceiling logs.
  `research-summary.json` contains paired timing results and derived counter metrics;
  `hardware-counters.json` retains raw per-block/per-core data. Register snapshot,
  diagnostic segment, partial Vulkan output, cleanup and validation are preserved.
- Tools: `ceiling-case.py`, `hardware-counters.py`, `gpu-readout/`. These require the
  explicitly prepared private lab and matching r23 kernel; they are not startup
  services or a general unattended launcher. Profile/registry backups stay on the
  phone in `/home/user/steam-exp/max-fps-lab`; they were not copied into this report.
