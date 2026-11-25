# Graphic driver optimization investigation

- Implemented game-performance follow-up (2026-11-20): [Poly Bridge 2 measurements and retained settings](ops/gpu/polybridge-performance/README.md).
  Replay readbacks and FEX pixel conversion were the principal simulation bottleneck; replacing Mesa did not establish a speedup.
  The historical read-only scope below describes this report's original investigation, not the later authorized implementation.
- Date: 2026-11-17, Europe/Rome.
- Follow-up: a user-authorized in-memory trace was subsequently measured; see **Measured trace follow-up** below. Statements about unmeasured performance in the initial investigation describe its original scope.
- Target: Samsung Galaxy S21+ SM-G996B, Exynos 2100, Mali-G78.
- Scope: current OpenGL/OpenGL ES stack, its kernel/display dependencies, Flatpak, and Waydroid.
- Output: this local Markdown report only. No driver or configuration changes were applied.
- Initial phone constraint: inspection used existing process information, logs, properties, and sysfs. No phone file was deliberately created, edited, or deleted; no application, benchmark, profiler, tracing session, package transaction, service change, or graphics setter was run during the initial investigation.
- Evidence labels: **Observed** means a read-only phone snapshot; **Source** means inspected code; **Historical** means existing project records; **Hypothesis** means a proposed explanation or optimization requiring measurement.
- Collection: this report combines the initial read-only snapshots in this conversation with the restarted specialist review. These are separate snapshots, not a synchronized performance trace.

## Main findings

1. **The display bridge is the strongest architectural optimization candidate.** Panfrost renders on the GPU, but the display bridge copies and converts pixels on the CPU before sending them through Samsung DECON. Removing that copy could improve CPU use, bandwidth, latency, and power. Its current share of frame time has not been measured.
2. **Mali-G78 support is a compatibility workaround, not a validated tuning profile.** The installed helper changes a G57 model-table ID to recognize G78 while retaining G57 metadata. Reproducible source-level support is a better foundation than further binary editing.
3. **Frame pacing needs validation against actual presentation.** Software vblank supplies nominal 120 Hz ticks independently of the panel-send worker. A 120 Hz mode or callback rate does not prove 120 newly presented frames per second.
4. **Thermal integration comes before higher clocks.** The existing workaround avoids a kbase thermal-controller panic by moving an active trip. Existing DVFS is functional; increasing its maximum is not an appropriate first optimization.
5. **There are three userspace graphics stacks to maintain.** Host Mesa, Flatpak GL extensions, and Android's Mesa can differ. Improving one does not automatically improve the other two.

## Current stack and confidence

| Component | Finding | Evidence and limit |
|---|---|---|
| Kernel | Linux `5.4.302-ProtonPlus-v6.1.0`, build `#23` | Observed in the initial snapshot; consistent with documented r22. The release string alone cannot prove exact source/binary identity. |
| Host Mesa | `26.3.0-r0` | Observed package version; GNOME Shell maps `libgallium-26.3.0.so`, EGL, GBM, and the render node. |
| Desktop | GNOME Shell Mobile `48.0-r13`, Mutter Mobile `48.0-r5`, Wayland | Observed initial package/session snapshot. |
| GPU/display split | Panfrost rendering on `18500000.mali`; `t2s_drm` drives the display | Observed driver association; source explains the CPU-copy bridge. |
| Display | Connected DSI, advertised `1080x2400`; nominal 120 Hz | Observed resolution and Android mode report; physical presentation rate remains unmeasured. |
| DVFS | `simple_ondemand`, nine OPPs, 130-858 MHz, 32 ms polling | Observed initial snapshot. Transition/residency counters demonstrate frequency changes, not an optimal governor. |
| Thermal snapshot | G3D 36 C; active trip 87 C | A single initial snapshot, not a load or thermal-safety test. |
| Waydroid | `1.6.3-r0`, MAINLINE, Mesa EGL/minigbm | Initial read-only property/package inspection. |
| Android GLES | `Mali-G57 MC14 (Panfrost)`, OpenGL ES 3.1, Mesa `26.0.8` | Existing SurfaceFlinger state. The renderer label is expected under the alias; it is not evidence that only G57 hardware features or fewer cores physically exist. |
| Flatpak | Existing Bazaar/Resources logs show unsupported PanVK GPU initialization | Restarted review found no running Flatpak application to inspect. Vulkan warnings do not prove OpenGL software fallback. |
| Sustained stability | UNKNOWN for the current complete r22 installation | Project records leave sustained GPU testing open; no load test was run here. |

- Source provenance matters: [r22 record](kernels/r22/README.md:11), [handoff](kernels/HANDOFF.md:11), and [recap](PHONE-RECAP.md:40) document the intended baseline. Some recap statements, such as no installed Flatpak apps, are older than live observations.
- The checked-in [kernel recipe](pmaports/current/linux-samsung-p3s/APKBUILD:5) still says `pkgrel=16`, although its patch list contains the later graphics changes. The [handoff](kernels/HANDOFF.md:33) identifies the pmbootstrap cache as the live recipe and warns about misleading headers in current copies. Recommendations below cite versioned r22 patches; reproduce and verify the actual build inputs before future implementation.

## Prioritized opportunities

| Priority | Proposed work | Expected value | Confidence / effort |
|---|---|---|---|
| P0 | Establish separate rendering, copy, queue, send, and physical presentation measurements | Prevent optimizing the wrong stage; supply a regression baseline | High diagnostic value; no measured performance gain yet |
| P0 | Audit thermal/cooling ownership, cached-temperature failure behavior, and DMA/fence correctness | Make sustained performance work reliable | Concrete integration concerns; substantial kernel work |
| P1 | Package source-level G78 support for each relevant Mesa build | Avoid model-table patch breakage and silent fallback | High maintenance value; speed gain UNKNOWN |
| P1 | Validate Flatpak acceleration after runtime updates and independently validate Android | Prevent runtime-specific loss of acceleration | Concrete update gap in helper design; current app fallback unproved |
| P1 | Reduce unnecessary display copy/conversion and damage expansion | Lower CPU/memory cost in the existing bridge | Strong source basis; effect depends on frame damage and allocation path |
| P1 | Tie presentation feedback to actual DECON completion/TE where possible | Improve scheduling accuracy and latency accounting | Concrete synthetic-vblank limitation; engineering needed |
| P2 | Design DMA-BUF import/direct scanout with a retained copy fallback | Remove the bridge's main CPU-copy stage | Largest architectural upside; highest implementation scope |
| P2 | Tune governor responsiveness and memory QoS after profiling | Reduce burst ramp latency or bandwidth stalls if demonstrated | Hypothesis; tradeoffs in heat, power, and CPU overhead |
| P3 | Per-app GTK renderer and shader-cache experiments | Improve startup or stutter for affected apps | Conditional; not a general speed switch |

## Display path: copies, formats, and synchronization

### What the code establishes

- [The copy routine](kernels/r22/patches/t2s-drm-decon.patch:227) invalidates source cache ranges, loops over pixels, optionally forces alpha, converts red/blue order, and cleans the destination. GPU acceleration therefore does not eliminate display-side CPU work.
- [The r22 color correction](kernels/r22/patches/t2s-drm-swap-rb.patch:7) defaults to swapping red and blue because the actual DECON window differs from its framebuffer metadata. Disabling this conversion would regress the owner-confirmed colors unless the format mismatch is fixed elsewhere.
- [Large copies](kernels/r22/patches/t2s-drm-decon.patch:287) use four strips on the big-core mask `0xf0`. Parallel copying is already implemented; recommending that as a missing optimization would be inaccurate.
- [Double buffering](kernels/r22/patches/t2s-drm-decon.patch:478) waits for the previous send worker before reuse and merges current and previous damage into a bounding rectangle. Two small, distant updates can consequently cause a much larger copy.
- [Framebuffer allocation](kernels/r22/patches/t2s-drm-decon.patch:606) creates a cached source alias for suitable local shmem, but excludes imported buffers. Performance of local and imported sources must be distinguished.
- [The exposed scanout formats](kernels/r22/patches/t2s-drm-decon.patch:634) are XRGB8888/ARGB8888 with LINEAR modifier. The current display bridge does not advertise compressed scanout.

### Optimization proposals

1. **Measure before changing the copy loop.** Existing [statistics support](kernels/r22/patches/t2s-drm-decon.patch:347) reports averages for copy, wait, send, and pixels. It was not enabled here because enabling it writes a phone setting and generates logs. A future authorized measurement should add or collect percentiles, damage coverage, and queue-to-present timing; averages can conceal stutter.
2. **Fix the format contract at its source.** Investigate whether DECON can consume a compositor-compatible format or the compositor can allocate the actual DECON order. Removing a conversion is preferable to merely accelerating it, provided alpha, blending, screenshots, and color correctness remain intact.
3. **Reduce damage amplification.** Evaluate per-buffer damage history or a bounded region/tile representation instead of always merging two frames into one rectangle. Both buffers must still contain correct unchanged pixels; simply dropping previous damage is incorrect.
4. **Audit source mapping and cache operations.** Confirm the hot allocation path and imported-buffer behavior. The [cache helper](kernels/r22/patches/t2s-drm-decon.patch:184) constructs scatterlist DMA addresses from physical pages: check that against the actual DMA/IOMMU and ownership contract. This is a correctness audit item, not a demonstrated corruption bug. Never remove synchronization just to improve a benchmark.
5. **Evaluate CPU-copy scheduling only after profiling.** Four big cores can improve latency but compete with the compositor, applications, and thermal budget. Tune strip thresholds and affinity against frame-time and energy data; do not assume more workers are better.
6. **Longer term: direct import/scanout.** Bridge compositor buffers to DECON using a proper import, format, DMA/IOMMU, and fence contract. Preserve the existing copy path for unsupported buffers. If direct scanout cannot be implemented, evaluate a supported hardware blit/format-conversion path only after identifying actual hardware/API support; no suitable accelerator was established here.

- Calculated workload, not a measurement: one full `1080 * 2400 * 4` frame contains 10,368,000 bytes. At nominal 120 full updates per second, a single read-plus-write CPU copy transfers at least 2,488,320,000 bytes/s of pixel payload, before cache effects, GPU rendering, and display reads. Partial damage can reduce this significantly.
- Historical [source comments](kernels/r22/patches/t2s-drm-decon.patch:347) describe about 13 ms for the blocking panel send. This is not a current measurement. If that cost still applies serially per frame, it would exceed an 8.333 ms 120 Hz budget; worker overlap and actual hardware timing must be measured before drawing a throughput conclusion.

## Presentation feedback and frame pacing

- [Software vblank](kernels/r22/patches/t2s-drm-vblank.patch:7) uses a fixed-phase hrtimer. [Flip events](kernels/r22/patches/t2s-drm-vblank.patch:216) can be delivered on the next tick while the panel-send worker completes separately.
- The [timestamp implementation](kernels/r22/patches/t2s-drm-vblank.patch:97) returns nominal epoch-based timing with zero reported error. This does not establish accuracy relative to panel presentation.
- **Observed log evidence:** Bazaar reported duplicate presentation feedback differing by 8.333 ms, one nominal 120 Hz interval. That is a timing-accounting warning, not a measured frame-drop rate or proof that the bridge caused it.
- Proposed work: map the available DECON TE/frame-done signals to DRM timing, distinguish source-buffer release from display presentation, and validate event ordering and lifetime rules under queued commits, rotation, blank/unblank, and recovery. Preserve the software fallback where real events cannot be exposed reliably.
- Repeated Clutter timeline warnings occurred in startup logs. Check reproducibility and steady-state relevance before treating them as a driver bottleneck.
- A future lower-refresh comparison could identify a power/latency tradeoff, but alternative modes were not validated. The existing module's refresh parameter is read-only at runtime; do not present a refresh change as a harmless live toggle.

## DVFS, memory bandwidth, and thermals

- **Observed:** frequency transitions and residency at multiple OPPs show that DVFS already operates. There is no evidence that the GPU is permanently stuck at 130 MHz.
- [Governor configuration](kernels/r22/patches/panfrost-g78-dvfs.patch:129) uses thresholds 70/15 and [32 ms polling](kernels/r22/patches/panfrost-g78-dvfs.patch:251). One polling interval spans roughly 3.84 nominal 120 Hz frame periods. Burst ramp delay is plausible, but this ratio is not a measured latency penalty.
- The [858 MHz cap](kernels/r22/patches/panfrost-g78-dvfs.patch:32) follows historical SoC hangs at 949 MHz. Keep the cap; the current complete stack lacks sustained-load validation.
- [The thermal workaround](pmaports/current/device-samsung-t2s/t2s-gpu.initd:27) moves the active G3D trip from 65 C to 87 C because the stock kbase cooling path could panic after handover to Panfrost. Proper cooling-device ownership and integration deserve investigation before further thermal or clock changes.
- [The TMU fix](kernels/r22/patches/panfrost-g78-dvfs-tmu-fix.patch:29) avoids synchronous thermal IPC from devfreq by reading cached temperature. Missing or invalid temperature leaves the requested frequency uncapped by this particular check; other limits may still apply. Audit stale-data detection and safe fallback. A comment describing a one-second update cadence is not a guarantee if the thermal thread stalls.
- The patch also serializes clock changes against runtime PM. Preserve that protection when experimenting with governor policy.
- Future experiments: compare the current governor with a bounded faster response, inspect whether memory throughput follows actual rendering/copy demand, and correlate GPU busy time, CPU work, memory stalls, temperature, and frame deadlines. The [memory QoS request](kernels/r22/patches/panfrost-g78-dvfs.patch:230) exists already; do not blindly increase bus floors.
- Reject an optimization if a short initial gain turns into earlier thermal throttling, higher idle power, worse tail latency, or reduced stability.

## Mesa model support and runtime consistency

- [The helper](pmaports/current/device-samsung-t2s/t2s-mesa-g78.py:24) aliases G57 product ID `(9,0,3)` to G78 `(9,2,2)`. It preserves color/depth tilebuffer sizes `16384/8192` and rate metadata `2,4,8,32,32,8`.
- [The binary edit](pmaports/current/device-samsung-t2s/t2s-mesa-g78.py:58) changes the ID only. Model names, counter metadata, quirks, and other assumptions are inherited. The working GLES renderer is useful evidence of enablement, not a conformance result.
- [The matcher](pmaports/current/device-samsung-t2s/t2s-mesa-g78.py:31) understands only two specific layouts. [The install record](install-bundle/README.md:101) already documents a Mesa layout change causing a software fallback with an older helper.
- Proposed improvement: build a real G78 model entry in a versioned Mesa package with accurate properties, quirks, performance-counter definitions, and device revision handling. Validate the compiler architecture and hardware feature assumptions rather than changing identification alone. Do not overwrite the G57 entry in the long-term implementation.
- A larger tilebuffer or different instruction/rate table is not justified by current evidence. Compiler/model changes must come from verified hardware knowledge, upstream review, and correctness/performance tests.
- [Host and Flatpak patch scope](pmaports/current/device-samsung-t2s/t2s-mesa-g78.py:77) excludes Android and Vulkan. The helper explicitly notes that Flatpak updates create fresh deployments which are not patched until the next boot.
- Proposed improvement: use reproducible runtime builds or a supported graphics-extension arrangement, and independently verify acceleration after deployment changes. If the existing workaround remains temporarily, design update detection, version validation, failure reporting, and safe handling of mapped libraries. Running the current patcher was not part of this investigation.
- Host updates alone will not replace Android Mesa `26.0.8`. Treat Android renderer changes as a separate compatibility and correctness task.

### What current upstream sources add

- The official [Panfrost support table](https://docs.mesa3d.org/drivers/panfrost.html) lists Valhall v9 G57/G68 with GLES 3.1 and desktop GL 3.1; G78 is absent. These entries do not confer supported or conformant status on this patched G78 installation.
- Current [model definitions](https://gitlab.freedesktop.org/mesa/mesa/-/blob/main/src/panfrost/model/pan_model.c) give G68 the counter family `G78`, whereas G57 uses `G77`. Both retain the same tilebuffer sizes and rate values used by the local alias. Investigate accurate G78 counter metadata; do not infer that its tilebuffer needs enlarging simply because it has 14 cores.
- The [model structure](https://gitlab.freedesktop.org/mesa/mesa/-/blob/main/src/panfrost/model/pan_model.h) defines rates per clock per shader core, and now includes minimum-core-count and required-feature fields. Multiplying the rates or tilebuffer values by 14 would be unjustified. The evolving structure also makes future binary-signature breakage a concrete maintenance risk. Upstream `main` is not the installed 26.3.0 source revision.
- [GPU properties](https://gitlab.freedesktop.org/mesa/mesa/-/blob/main/src/panfrost/lib/pan_props.c) derive core count from `shader_present`; [Gallium screen setup](https://gitlab.freedesktop.org/mesa/mesa/-/blob/main/src/gallium/drivers/panfrost/pan_screen.c) uses it in the renderer name. Thus `MC14` is consistent with 14 reported cores despite the borrowed G57 name. There is no evidence that the alias reduces the physical core count.
- [Compiler quirks](https://gitlab.freedesktop.org/mesa/mesa/-/blob/main/src/panfrost/compiler/bifrost/bi_quirks.h) contain specific workarounds for older architecture revisions which do not activate for architecture 9. That does not establish complete G78 errata coverage, but it also does not support inventing a missing compiler switch. Review the actual [Valhall compiler paths](https://gitlab.freedesktop.org/mesa/mesa/-/blob/main/src/panfrost/compiler/bifrost/bifrost_compile.c) with the correct product/revision.
- Official [drm-shim guidance](https://docs.mesa3d.org/drivers/panfrost/drm-shim.html) offers workstation-side compiler/shader investigation. This is a useful next step while the phone remains read-only; compilation results do not establish on-device correctness or speed.
- The [device-package trigger](pmaports/current/device-samsung-t2s/device-samsung-t2s.trigger:4) suppresses patcher failures with a successful exit. A future package workflow needs visible acceleration-health checks, not merely a successful package transaction. The earlier [reinstall notes](scripts/userspace/05-light-flatpak.md:14) document an actual software-fallback incident after Mesa changed.
- Official [Flatpak extension guidance](https://docs.flatpak.org/en/latest/extension.html) explains separate GL extensions. Future checks should inspect the selected extension, including `flatpak --gl-drivers`, rather than assuming sandboxed applications use host Mesa.

## Application-level options

- **GTK renderer selection:** Vulkan initialization failures in existing logs are real, but do not identify the final renderer. A future per-app GL experiment is reasonable only after identifying whether that app uses hardware GL, software Vulkan, or another fallback. Do not apply a global renderer override to all applications based solely on a warning.
- **Shader caches:** verify warm versus cold startup and whether existing cache settings permit reuse before changing cache size or location. Compilation stutter and display-copy cost are different problems. No caches were read recursively, deleted, regenerated, or prewarmed here.
- **Waydroid:** retain its confirmed hardware GLES path while investigating copies and synchronization between SurfaceFlinger, its Wayland surface, and Mutter. A reported Android 120 Hz mode is not a proof of zero-copy or 120 Hz physical delivery.
- **Memory:** the initial snapshot had about 3.0 GB available memory and near-zero memory PSI averages. Swap use alone does not demonstrate a current graphics memory bottleneck. Historical shrinker messages merit correlation with stutter, not immediate memory-policy changes.
- **Realtime scheduling:** existing logs reported unavailable RealtimeKit and a high-priority fallback. Actual scheduling and deadline impact remain unknown; installation or blanket priority changes are not supported by this evidence.
- **Warnings that should not be overinterpreted:** render-only card1 lacking a modesetting backend is consistent with the separate display/render design; RADV rejecting non-AMDGPU hardware is not evidence that Panfrost OpenGL failed.

### Specific future experiments and unsuitable shortcuts

- [GTK runtime documentation](https://docs.gtk.org/gtk4/running.html) documents `GSK_RENDERER=gl`/`opengl`. A future per-app comparison can select this renderer if that application's default uses an unsuitable Vulkan path. This affects GTK rendering, not GNOME Shell's compositor. `GSK_GPU_DISABLE` disables optimizations and is a diagnostic tool, not a speed preset.
- [Mesa environment documentation](https://docs.mesa3d.org/envvars.html) documents shader-cache controls and `MESA_SHADER_CACHE_SHOW_STATS=true`. Use hit/miss and cold/warm evidence before changing cache size or placement. Do not disable the cache as a general optimization.
- **Vulkan is separate work.** The support table does not list working Vulkan for its v9 row. However, the current [PanVK build](https://gitlab.freedesktop.org/mesa/mesa/-/blob/main/src/panfrost/vulkan/meson.build) includes architecture 9: do not confuse missing validated G78 support with an absence of all v9 implementation code. The local archived Vulkan package is experimental and nonconformant, not the current OpenGL optimization path.
- [Zink](https://docs.mesa3d.org/drivers/zink.html) implements OpenGL over Vulkan. It cannot bypass the need for a working underlying Vulkan implementation on this GPU.
- Do not spoof G610/v10, force API-version claims, increase tilebuffer/rate values without hardware evidence, or apply generic `PAN_MESA_DEBUG` recipes from other GPUs. Disabling AFBC/cache or forcing packing can remove useful capabilities or change correctness; no need for these overrides was demonstrated.
- Do not treat `MESA_NO_ERROR` as a system-wide optimization: Mesa documents undefined behavior for invalid API usage when checks are disabled. API-version overrides do not implement missing features.
- Official [Panfrost benchmarking guidance](https://docs.mesa3d.org/drivers/panfrost/benchmarking.html) emphasizes control of cooling, frequencies, and CPU placement. Its generic performance-measurement advice does not override this port's historical hangs and thermal integration constraints.

## Future validation plan, not executed

| Stage | Required evidence | Success criterion |
|---|---|---|
| Baseline provenance | Exact kernel source/patch order, DTB, host/runtime/Android Mesa versions, active renderer and relevant environment | Reproducible baseline, with every workload tied to its actual graphics stack |
| Correctness | GLES/OpenGL test suites appropriate to supported APIs, color/alpha tests, damage, rotation, blank/unblank, imported buffers | No new rendering defects or lost synchronization; no claim of conformance without results |
| Pipeline timing | GPU job duration, copy time, cache work, damage pixels, previous-send wait, queue depth, send time, real presentation | Identify the dominant stage; report medians and p95/p99, not FPS alone |
| Representative use | Shell scrolling/overview/keyboard, a GTK Flatpak, Android UI, a bounded GL workload | Improvement in target frame deadlines without regression elsewhere |
| Thermal and energy | Frequency/residency, sensor freshness, cooling state, power, idle behavior, sustained temperatures | Gains persist under load and do not rely on relaxing limits |
| Change isolation | One copy, format, pacing, model, or governor change at a time, with rollback | Attribute changes to measured causes; preserve a known-good fallback |
| Runtime update test | Host and Flatpak runtime replacement plus a fresh app launch; Android checked independently | Acceleration survives updates and failures are visible |

- New workloads, shader compilation, tracing, statistics enablement, refresh/frequency changes, package builds/deployment, and reboot tests can create files or change state on the phone. They are outside this investigation and require a later change in the user's read-only constraint.
- No speedup percentage is promised: GPU utilization, actual copy/presentation distributions, sustained power, and current GLES correctness-suite results are UNKNOWN.

## Collection limitations and failure handling

- The restarted live review stopped after `sudo -n ls -la /sys/kernel/debug/dri` returned `No such file or directory`, following the repository's stop-on-failure rule. Debugfs was not mounted or enabled.
- A process-map command produced too much output for its return budget; only captured evidence is used. Existing log filtering was bounded, so absence of a fault/fallback in the capture is not proof of absence.
- No Flatpak application was running in the restarted process snapshot. No app was launched to obtain a renderer string.
- Older project documentation is retained as historical evidence rather than silently treated as current telemetry.
- Some official GitLab requests failed through the web tool; the Mesa specialist subsequently retrieved the cited source directly over read-only HTTPS without creating local files. The Mesa 26.3 release-notes request failed, so no release-specific speedup or recommended upgrade version is asserted.
- Investigation subagents: `gpt-6.1-sol` with high reasoning for live read-only diagnostics; `gpt-6.1-terra` with high reasoning for kernel/display code review; `gpt-6-astra` with high reasoning for Mesa/upstream analysis.

## Measured trace follow-up

### Scope and restoration

- User authorization: temporary tracing in kernel memory, results streamed to the computer, no regular phone files written, tracing settings restored afterward.
- Capture duration: **40.0789 seconds**, with **236,976 events** and **123 passive process/frequency samples**. The actual sampling interval was approximately 0.30 seconds because sampling itself takes time.
- Workload: normal, uncontrolled user activity. GNOME Software submitted 9,010 GPU jobs, GNOME Shell 1,046, and Xwayland 4. This is neither a pure compositor benchmark nor a controlled before/after experiment. SurfaceFlinger was nearly idle.
- Method: an isolated tracefs instance with a monotonic clock and a 4,096 KiB per-CPU ring buffer. Enabled existing GPU scheduler, fence, DRM vblank, and workqueue events. No app was launched, driver replaced, package installed, frequency changed, or thermal limit changed.
- The kernel exposes only the `nop` tracer and lacks function-tracing interfaces. Function-duration tracing could not be used; the capture therefore uses event pairs and existing worker boundaries. Shader counters, direct copy-function duration, and hardware presentation events remain unavailable.
- Integrity: all eight CPU buffers reported **zero overruns, zero commit overruns, and zero dropped events**. Their total entries equal the parsed event count. This checks retention, not instrumentation overhead or completeness of uninstrumented stages.
- Cleanup verified twice: the temporary tracefs instance was removed; global `tracing_on=0`, tracer `nop`, event enable state, clock, and buffer size matched the original values. Display statistics remained off, governor remained `simple_ondemand`, maximum remained 858 MHz. No regular phone file was created or changed by the measurement commands. Ordinary OS activity and user interactions were not frozen.

### Measured elapsed times

| Quantity | Samples | Median ms | p95 ms | p99 ms | Maximum ms |
|---|---:|---:|---:|---:|---:|
| GNOME Shell GPU job enqueue to completion | 1,046 | 0.299 | 1.356 | 3.114 | 4.659 |
| GNOME Software GPU job enqueue to completion | 9,010 | 0.707 | 6.805 | 15.296 | 49.223 |
| Four parallel CPU-copy strips, first start to last finish | 324 groups | 1.823 | 2.672 | 2.869 | 3.350 |
| Display-send worker | 520 | 5.012 | 8.180 | 10.079 | 10.457 |
| First copy-strip start through associated send-worker end | 324 | 4.998 | 10.164 | 12.533 | 13.078 |
| Last copy-strip end to send-worker start | 324 | 0.053 | 0.252 | 0.455 | 0.998 |

- Quantiles use linear interpolation. Each row has its own sample population; **do not add the table rows**.
- GPU job latency includes software queueing, dependency handling, driver work, and GPU completion. A GPU job is not an application frame and is not a shader-only execution measurement. Scheduler tracepoint semantics are documented in the upstream [scheduler events](https://raw.githubusercontent.com/torvalds/linux/v5.4/drivers/gpu/drm/scheduler/gpu_scheduler_trace.h) and [entity implementation](https://raw.githubusercontent.com/torvalds/linux/v5.4/drivers/gpu/drm/scheduler/sched_entity.c).
- Workqueue durations are **elapsed wall time**, including preemption and sleeping, not CPU consumption. `t2s_send_work` includes blocking panel submission/waiting. It is not a 5 ms CPU pixel-copy routine.
- All 520 send workers and all 1,296 copy-strip workers paired successfully by worker TID and work pointer. The strips form 324 non-overlapping groups, each with one worker on CPUs 4, 5, 6, and 7. Each group maps to a unique next send worker, consistent with the source's copy-then-queue sequence.
- The combined copy-to-send interval omits earlier mapping, previous-send waiting, and other commit work. It is not full commit latency, GPU-to-photon latency, or the panel's physical presentation time.
- The 324 groups cover the large-copy path. Smaller copies execute outside these strip-worker boundaries; their duration is not separately measured here.
- A 120 Hz period is 8.333 ms. **22/520 sends (4.23%)** exceeded that duration. **144/324 large-copy-to-send intervals (44.44%)** exceeded it. These are elapsed-duration comparisons, **not measured missed-frame percentages**: software vblank, asynchronous workers, and the mixed workload prevent that interpretation.
- Send start intervals had a 16.646 ms median but long idle gaps. Dividing the capture by send count, or interpreting the interval median as a sustained panel frame rate, would be misleading.

### GPU, CPU, and frequency interpretation

- The trace matched all **10,060 scheduler job submissions to completions**. GNOME Software accounted for **89.56%** of submitted jobs; its tail latency is a separate application concern from Shell's shorter job latencies.
- Panfrost hardware-driver fence lifetimes were also observed. Vertex/tiler-slot median was about 0.031 ms, p95 0.840 ms; fragment-slot median about 0.189 ms, p95 7.956 ms. These intervals include driver/queue/runtime-power effects and cannot be called shader execution time. [Upstream Panfrost job code](https://raw.githubusercontent.com/torvalds/linux/v5.4/drivers/gpu/drm/panfrost/panfrost_job.c) provides the slot/fence context, but this downstream kernel may differ.
- The union of intervals with a Panfrost driver fence outstanding was approximately **4.969 seconds, 12.40% of capture wall time**. This is an outstanding-fence proxy, **not a hardware GPU utilization counter**. Slots can overlap; summing their lifetimes would double-count overlap. Whole-window averages can hide busy bursts.
- Devfreq recorded **86 transitions**. Its residency delta accounted for only **10.457 seconds of the 40.079-second capture**; the cause of missing accounting was not established. The 510.5 MHz weighted mean applies only to accounted residency. The coarse frequency samples had an approximately 301.6 MHz arithmetic mean. Neither is a GPU busy-time mean or a basis for selecting a new governor.
- No `power/gpu_frequency` trace events were emitted even though sampled frequency changed. The existing custom DVFS path does not supply a usable event-based frequency timeline in this capture.
- CPU busy time averaged **12.57% of eight-core capacity**; individual cores and short intervals were much busier. This does not rule out short scheduling bottlenecks or account for heterogeneous core capacity and CPU frequency.
- GNOME Shell's stable observed threads accumulated about **2.264 seconds of CPU execution** and **300.7 ms runnable wait** over the sampled interval. Its main thread accumulated **252.1 ms runnable wait**, concentrated during the busy 20-30 second region. This is accumulated run-queue time, not one long stall and not GPU-fence blocking time.
- SurfaceFlinger accumulated approximately **11.7 ms CPU time**, with no observed RenderEngine CPU movement. This capture cannot support conclusions about active Waydroid rendering.
- G3D was **38 C before and 34 C after**. Only endpoints were measured; peak temperature and sustained thermal behavior remain unknown. There is no evidence here to prioritize raising thermal limits or clocks.
- There were **133,878 dependency trace events**, but repeated observations are not unique dependencies or independent stalls. Event counts alone do not quantify dependency-wait cost.

### What to optimize first, based on this capture

1. **Display submission/presentation synchronization.** The send worker occupies a material part of a nominal 120 Hz interval and sometimes exceeds it. Investigate the `fb_pan_display` wait, DECON completion/TE timing, and presentation feedback. A faster shader compiler would not directly remove this wait.
2. **Copy/format path.** Large copies add a measured median 1.823 ms strip window, before some unmeasured setup. Removing or reducing this work is worth investigating through matching formats, better damage handling, or a direct-import scanout design. The figure is a measured cost target, not a guaranteed 1.823 ms improvement: pipeline dependencies and synchronization would change too.
3. **GNOME Software's workload and dependency chain.** It dominates submitted GPU jobs and has a 15.30 ms p99 enqueue-to-completion tail. Examine redraw/submission batching, its renderer, and inter-job dependencies before global driver settings. The trace does not identify the application's higher-level UI action or prove why it emits those jobs.
4. **Burst scheduling and DVFS response.** Correlate busy-region Shell scheduling with display-copy workers and application work. Do not permanently boost priorities or lock maximum frequency from cumulative counters alone. Accurate event-level frequency accounting would be needed to attribute latency to frequency ramping.
5. **Keep source-level G78 support as a correctness/maintenance priority.** This trace shows an already accelerated workload; it supplies no before/after evidence that changing model metadata alone would increase FPS.

- **Measured optimization gain: UNKNOWN.** No optimized driver was installed and no settings were tuned. The capture identifies costs and priorities; a percentage improvement requires an authorized, controlled baseline-versus-change comparison.
- Trace overhead was not measured against a tracing-off control. Workqueue/fence event recording and passive sampling may perturb timing; no sustained stability, energy, shader-cache, or conformance claim follows.

### Local measurement artifacts

- Raw trace and passive snapshots.
- Derived metrics.
- [Measured timing plot](graphic-driver-trace.png).
- All artifacts reside on the computer, not the phone.

## Intensive in-memory GLES scenarios

### Method and completed measurements

- Date: 2026-11-17. This extends the passive/live-session trace with bounded, synthetic graphics workloads requested by the user.
- A native GLES harness was supplied over SSH stdin and Python `-c`, without uploading a script or executable. Python bytecode writing, Mesa disk shader caching, and process core dumps were disabled for the harness only. Shader source, framebuffer storage, trace buffers, and results stayed in memory until results were streamed to this computer.
- Confirmed renderer: **Mali-G57 MC14 (Panfrost), OpenGL ES 3.1 Mesa 26.3.0**. The harness refused to run without Panfrost. This measures host Mesa, not Flatpak's or Android's Mesa.
- The harness used surfaceless EGL, a texture-backed framebuffer, a fullscreen triangle, three warm-up draws per case, and `glFinish` after every iteration. A center-pixel read and GL error check followed each case. Compilation/context setup occurred outside the measured iteration loop.
- The four-case capture lasted **28.002 seconds**, including startup and two-second pauses between cases, and retained **174,216 events** with no reported overruns or dropped events. All four scenarios completed with return code zero and no stderr.

| Scenario | Framebuffer | Draws per iteration | Completed iterations | Median completion ms | p95 ms | p99 ms | Most-sampled GPU MHz |
|---|---|---:|---:|---:|---:|---:|---:|
| Light workload, capped at 120 iterations/s | 256x256 | 1 | 445 | 2.551 | 3.816 | 4.024 | 130 |
| Simple full-resolution fill | 1080x2400 | 1 | 5,211 | 0.945 | 1.044 | 1.616 | 312 |
| Dependent 32-iteration fragment shader | 1080x2400 | 1 | 737 | 6.845 | 7.809 | 7.963 | 858 |
| Eight-layer alpha blending | 1080x2400 | 8 | 3,016 | 1.431 | 2.298 | 2.484 | 858 |

- Completion includes Python/API submission, driver work, GPU execution and `glFinish` waiting. It is neither shader-only timing nor physical presentation latency.
- The light case achieved about 111.0 iterations/s under its cap; the uncapped cases achieved about 1,042.0, 147.3, and 603.1 completed iterations/s respectively. **These are offscreen harness rates, not display FPS.** The cap, automatic frequency changes and different shaders make direct throughput ranking inappropriate.
- The workload submitted **18,850 of 20,070 scheduler jobs**, approximately 93.92% of submissions. Existing browser/compositor activity contributed the remainder; this was not an otherwise idle, isolated GPU.
- Sampled G3D temperatures reached **57 C** in the heavy fragment-shader phase and **55 C** in the blending phase. These are short-run samples, not sustained thermal characterization.

### What these scenarios establish

1. **The GPU can be the important cost for shader-heavy rendering.** All 49 frequency samples in the 32-iteration phase were at 858 MHz, and completion median was 6.845 ms. The earlier native desktop trace does not imply that display copying dominates every possible graphics workload. Reducing expensive fullscreen fragment effects is worth evaluating for workloads of this kind.
2. **A simple full-resolution fill is inexpensive in this harness.** Its median was 0.945 ms with 47 of 49 frequency samples at 312 MHz. Resolution alone is not enough to classify a real application's bottleneck; shader complexity and rendering structure matter.
3. **Governor behavior follows workload intensity.** The capped light case stayed at 130 MHz, while the heavy shader reached the existing maximum. Its higher light-case completion time is not proof that drawing fewer pixels is slower: frequency, idle/runtime-PM, and pacing conditions differ.
4. **Eight blended draws do not imply eight full framebuffer DRAM round trips.** They target the same FBO and can retain intermediate colors in tile memory. The measured result is useful as a native blending baseline, not a standalone external-memory bandwidth benchmark.
5. **The synthetic heavy shader is specifically dependent arithmetic plus transcendental work.** Its 32 iterations use `sin` and `fract`; it is not a calibrated FLOP counter or a pure general-ALU benchmark. No claim about a specific hardware execution unit being saturated is established.

### Resolution-scaling experiment stopped by its guard

- Proposed comparison: the identical heavy shader at 1080x2400, 720x1600, and 540x1200, with only transient framebuffer allocations changing. No physical display resolution was changed.
- The repeated 1080x2400 case completed: 728 iterations, median **6.881 ms**, p95 **7.635 ms**, with all 50 frequency samples at 858 MHz. This is close to the first full-resolution result but is not a statistically controlled repeatability study.
- During the 720x1600 phase, the sensor reached the harness's **60 C stop guard**. The harness raised its stop condition, released its EGL context, and returned an error. The capture's cleanup disabled and removed the temporary trace instance.
- **No further phone tests were run after that stop.** The partial 720x1600 run is excluded from completion comparisons; 540x1200 was not measured. A resolution-scaling speedup remains UNKNOWN.
- The 60 C value was a conservative limit in this test harness, not a changed kernel thermal trip and not evidence that the hardware's thermal-throttling trip fired. Kernel thermal settings remained unchanged.

### Optimization implications and limits

- For the previously observed desktop path, retain display-copy and presentation synchronization as leading targets. For the heavy synthetic shader, also investigate effect/shader cost; one optimization priority cannot cover all workloads.
- A future rendering-resolution or effect-quality tradeoff could reduce fragment work, but the attempted scaling comparison did not complete. Do not assign a numerical benefit from the pixel-count ratio.
- Do not raise the GPU cap: the heavy case already reached 858 MHz, and repeated short tests raised temperature enough to trigger the harness guard. No clock increase, governor change, or thermal relaxation was tested or justified.
- `glFinish` after every iteration prevents ordinary CPU/GPU pipelining. Real applications with queued rendering may behave differently. Three warm-up draws and fixed case order do not equal stabilized clocks/thermals or randomized testing.
- The cache-disabled harness cannot measure persistent shader-cache benefits. Context compilation was excluded from iteration timing, and compiled shaders were reused in memory.
- The harness excludes compositor presentation, CPU display copies for its own offscreen frames, texture sampling, depth/stencil, MSAA, complex geometry, and substantial app logic. The center-pixel check is a sanity check, not full-image correctness validation.
- No source-level driver optimization was deployed. **Measured driver optimization gain remains UNKNOWN.** These results provide workload-specific baselines and identify where to investigate next.

### Preservation and local evidence

- Both captures report the temporary instance removed, all checked global trace settings restored, and all checked graphics/thermal settings unchanged: GPU min/max, governor, polling interval, display stats/refresh/vblank, and G3D active trip.
- No regular phone file was explicitly created, modified, or deleted by the harness. This does not claim that unrelated OS/authentication logs or user applications performed no writes.
- Local plotting initially found no installed Matplotlib module; a local SVG/PNG renderer produced the plot instead. This did not involve a phone package installation or change the measurements.
- Completed-scenario raw trace, samples, shader source and results.
- Stopped resolution-comparison trace and stop evidence.
- Derived scenario metrics.
- [Scenario timing plot](graphic-driver-scenarios.png).

## Implementation started (2026-11-17)

- t2s_drm 1.4 in [ops/gpu/t2s-drm](ops/gpu/t2s-drm/README.md): vblank phase-locked to the decon TE timestamp, page flips completed when the frame is latched, per-rectangle damage. Built against r22 (CRCs verified); not yet loaded on the phone.

## Vulkan (2026-11-17)

- Opt-in PanVK for the G78 (Valhall v9 on the Job Manager, Panfrost DRM 1.1) installed on the phone: run apps with
  `t2s-vulkan COMMAND`; no system ICD, so GNOME/GTK keep using GL. Experimental and not conformant (no CTS run).
- Implemented on top of the archived Lock283 port: indirect and multi-draw indirect draws, precompiled-kernel
  dispatch (fill buffer, query copy, indirect dispatch), layered rendering and multiview, correct
  firstVertex/firstIndex/firstInstance, safe command buffer re-submission. Verified with 23 offscreen pixel tests,
  a Wayland swapchain test, vkcube and vkmark (all scenes, no GPU faults, 60 C guard).
- Hazard found: GPU fault storms or SIGKILL of a GPU client can freeze gnome-shell on this 5.4 kernel; recovery
  needed `sync` + `reboot -f` twice during development.
- Details, rollback and next steps: [ops/gpu/vulkan/README.md](ops/gpu/vulkan/README.md).
