# Poly Bridge 2 performance investigation - 2026-11-20

Later cross-engine research: [shared driver limits and Unreal work priorities](SHARED-DRIVER-CEILING.md).
Controlled VSync override established no gain; raw G78 counters point to texture/memory traffic.
No Unreal benchmark or engine-wide speedup has been established.

Later screen-on inspection: [current native-resolution settings and frame-time breakdown](SCREEN-ON.md).
The user had restored Very High shadows / Extreme AA at 2400x1080; that observation
left those settings unchanged. The earlier retained preset and headless tests below
describe the preceding optimization session.

Poly Bridge 2's replay capture caused expensive texture readbacks and scalar pixel
conversion under FEX. Disabling **Settings -> Other -> Replays** removed the main
simulation bottleneck. Changing graphics drivers did not produce a comparable gain.

## Configuration to keep

- Original Debian Mesa **26.1.6-1**, Panfrost, WineD3D, Proton 11.0 (ARM64).
- Replays **off**; Shadow Resolution **Medium**; Anti-Aliasing **Default**.
  These last two settings reduce image quality relative to the original Very High
  shadows and Extreme Quality anti-aliasing. Replay recording becomes unavailable.
- Normal Unity rendering/job settings and normal CPU governors/limits. The direct
  rendering experimental stack used less CPU but had worse frame-time tails than
  the retained configuration.
- The validated timer fallback loads when Steam starts. It is outside `/lib/modules`
  and is not a boot-time module. No kernel image or firmware was flashed.
- Experimental NTSYNC and GPU LLC modules are not part of the retained profile.

## Measurements

All rates below count the game's **GLX swap submissions**, not physical panel
presentation. The phone panel was off during these measurements. Workload: existing
saved bridge in **1-01 Ten Meter Simple Bridge**, 1280x720, private headless Mutter
monitor at 120 Hz, Steam overlay disabled, identical Gallium FPS/CPU HUD enabled.
Physics comparisons use 20% simulation speed to keep the same bridge crossing inside
a bounded capture. These are short scene tests, not a sustained all-level benchmark.

| Final original-Mesa / normal-renderer / Medium + Default physics test | Submissions/s | p95 interval | Game CPU ms/submission |
|---|---:|---:|---:|
| Replays on | 18.33 | 98.77 ms | 101.30 |
| Replays off | 83.30 | 14.55 ms | 24.68 |

- This matched graphics comparison improved submission rate about **4.5 times** and
  reduced game CPU time per submission about **76%**. Total CPU use rises because
  many more frames are rendered; CPU time per frame is the useful efficiency measure.
- The original Mesa stack, normal Unity renderer, and server-side Wine synchronization
  achieved **83.80 submissions/s, p95 13.86 ms**, with the same faster game settings.
  It used 24.88 game CPU ms/submission, versus 20.81 for direct rendering. The default
  renderer is retained for better frame times.
- Separately, lowering only the graphics settings in the direct-rendering build scene
  improved 26.76 to 74.24 submissions/s, p95 42.88 to 15.76 ms. Replays were still on
  in both of those captures.
- CPU percentages in raw files use **100% per CPU**, not 100% for all eight CPUs.
  Results at the user's normal resolution can differ from the 1280x720 benchmark.

### Driver and scheduling experiments

| Build scene experiment | Submissions/s | p95 interval | Conclusion |
|---|---:|---:|---|
| Original Mesa, server synchronization | 27.43 | 41.04 ms | Baseline, original graphics quality |
| `mesa_glthread=true` | 27.49 | 41.00 ms | No established gain |
| NTSYNC backport | 27.36 | 40.20 ms | No established gain in this scene |
| Mesa 26.2.6 + LLVM 22 | 27.27 | 40.95 ms | No established gain |
| Main thread on CPU 7 | 28.12 | 39.28 ms | Small preliminary difference, not a default |
| CPU minimum frequencies temporarily raised to existing maxima | 28.15 | 37.64 ms | More CPU capacity, little rate gain; reverted |
| Direct Unity rendering + 3 job workers | 26.72 | 42.62 ms | Less CPU, no rate gain at original quality |

- Mesa 26.2.6-1 and LLVM 22.1.8 were downloaded using isolated, signed Debian package
  lists and extracted into the chroot's `/opt/t2s-mesa-26.2.6`. Installed Mesa packages
  and holds were not replaced. Actual loaded library paths were recorded. The isolated
  build still uses the G57 metadata alias for G78; a renderer name is not proof of
  source-level G78 support or conformance.
- The memory bus already reached its listed maximum, 3172000 kHz, at 858 MHz GPU.
  The r23 Panfrost DVFS patch supplies this memory QoS request.
- Stock Samsung code requests GPU system-cache ways; Panfrost does not. A temporary
  module requested 16 GPU LLC ways through the existing Samsung API, verified readback,
  and released them on removal. Control / LLC / control rates were 26.76 / 26.50 /
  26.66. No GPU register/coherency-routing writes were made. No gain was established.
  This allocation-only test does not rule out benefits from a complete routing/hint
  integration; those hardware settings were not changed.
- Outstanding fragment-fence intervals cover roughly 85% of some build captures.
  This is a system-wide queue-occupancy proxy, **not shader-core utilization**. A
  separate 20% utilization display does not establish 80% usable spare GPU capacity.
- Vulkan/DXVK is not enabled: the project's patched PanVK deliverable is musl, while
  this Steam runtime is glibc. A compatible glibc build and game-specific validation
  remain necessary. Existing PanVK/kernel lost-fence reports preclude treating a
  driver switch as a proven improvement. See `../vulkan/README.md`.

### Optional frame limiter, not retained

- Debian arm64 MangoHud 0.8.4, fmt 12 and spdlog 1.17 were extracted into the isolated
  chroot prefix `/opt/t2s-mangohud`, without replacing installed packages. Package
  hashes are preserved. Its shim and OpenGL libraries loaded in the actual game.
- `MANGOHUD_CONFIG=no_display,fps_limit=60` achieved **59.99 submissions/s**, median
  16.71 ms, p95 19.68 ms. Game CPU was 195% versus 206% uncapped; median middle-core
  frequency also fell from 2.236 to 1.508 GHz. CPU time is not a power measurement.
  This is available for future testing, not injected by the production launcher.
- A combined direct-rendering + early-limiter variant failed the bounded startup
  readiness check. Its cause is unconfirmed; no performance result is claimed.
- The first download attempt requested spdlog's virtual ABI dependency directly.
  Resolving its real provider, `libspdlog1.17`, allowed the isolated staging to finish.
- Limiter option semantics: [MangoHud upstream documentation](https://github.com/flightlessmango/MangoHud#hud-configuration).

## Profiling evidence

- `physics-cpu-dso.txt`: about 71% of sampled user CPU time was in FEX-generated code.
  The hottest region decoded as a 32-bit load / byte rotation / store loop, using
  `LDAPR`, `ROR`, and `STLR`, rather than physics arithmetic or a wait loop.
- WineD3D's CPU stacks also contained `gl_glGetTexImage`. Disabling the Replays setting
  produced the measured rate change and removed that dominant pixel-loop hotspot.
- `physics-no-replays-cpu-dso.txt` preserves the corresponding later CPU profile.
  Samples have zero reported losses; these profiles are diagnostic, separate from
  the submission-interval captures.
- One downstream RT scheduler clock warning appeared in wineserver's normal epoll
  wait, before the LLC module loaded. Its cause is unestablished. The stack does not
  establish an NTSYNC defect; NTSYNC is nevertheless left experimental without a
  measured benefit. No kernel reboot is needed for the retained settings.

## Timer defect and workaround

- Before the fallback, `CNTFRQ_EL0` returned zero on CPUs 0-3 and inconsistent values
  on CPUs 4-7. Wineboot could spin while scaling a zero frequency. The device tree
  specifies **26 MHz**, and elapsed counter measurements independently agree on all
  eight CPUs. This corrects reported frequency, not the hardware counter rate.
  The underlying cause of the invalid register reads is unconfirmed.
- `timer-fallback/t2s_timer_fallback.c` clears EL0 counter-access bits on each CPU so
  the **existing kernel timer-read trap handlers** supply correct values. It handles
  online CPUs and CPU PM exit, captures access masks, and restores them on removal.
  It does not attempt a privileged write to firmware-owned `CNTFRQ_EL0`.
- Correct reads were verified on all CPUs, after idle, after module removal/reload,
  and through the installed Steam launch helper. Counter trapping adds unmeasured
  read overhead; this is a correctness workaround, not a claimed FPS optimization.
- Installed module: `/home/user/steam-exp/compat/t2s_timer_fallback.ko`.
  Host launcher `../steam-experiment/steam-phone` calls `prepare-timer.sh`, which checks
  the exact recorded kernel release/version and module SHA-256 before loading it.
  A different kernel needs a rebuilt and retested module and updated metadata/hash.
- Tested module SHA-256:
  `41ceda569a5ffb325afba9f0d9581381e0ab55516f65841eacd4b0ee17640f9d`.
- Rebuild from the prepared r23 source: `make -C timer-fallback modules`. Its Makefile
  records the toolchain and prepared-tree location. Do not install untested modules
  into `/lib/modules` or introduce boot-time autoloading.

## NTSYNC backport

- `ntsync/` preserves Linux v6.14 upstream driver, UAPI, self-test sources and hashes,
  plus the exact 5.4 compatibility patches. Algorithms were retained; adaptations
  cover exported timer APIs, compat ioctl dispatch, and disabled lockdep assertions.
- Upstream self-test body with the prepared 5.4 test harness: **11/11 pass**, including
  wait-any/all, alerts, mutex/semaphore/event behavior, and multithreaded stress.
  One upstream assertion incorrectly expected a newly allocated event FD to equal
  zero; the preserved patch makes it accept a nonnegative FD like the other creates.
- Proton's wineserver reported `ntsync: up and running.` during those game cases.
  `PROTON_NO_NTSYNC=1` selects server-side synchronization in this particular build;
  its log and absence of NTSYNC descriptors were checked. No production autoload.

## Reproduce and inspect

- `phone.py` sends Python over USB SSH to `user@172.16.42.1` without shell quoting
  arbitrary script contents. Launch/configure the private display before using the
  phone-only helpers. They are not a generic unattended setup script.
- `launch.py LABEL [ENV=VALUE ...] -- [Unity arguments...]` closes the previous game
  with SIGTERM, waits for the prefix server, mutes both speaker amplifiers, and starts
  the fixed-resolution test. It never SIGKILLs GPU clients.
- `scenario.py LABEL` selects the known saved bridge and validates scene pixels.
  `measure.py LABEL SECONDS [build|physics]` captures submissions, fences, thread CPU,
  affinity, temperatures, memory and frequency samples, then SIGSTOPs the game.
  Build captures require matching scene pixels. Physics preflight images must also
  be visually checked for the intended scene and speed.
- Host analysis: `python3 analyze.py RESULT.json RESULT.trace`.
- Evidence directory: `../../logs/2026-11-20-polybridge-performance/`.
  `excluded-runs.json` identifies wrong-menu/level/settings captures. They are not
  performance results. Do not combine animation phases or unverified scenes.
- Keep the panel-off/temperature guard active; avoid phone downloads and unrelated
  work during captures. The first guard expired during a long between-turn pause;
  the panel was found on and immediately reblanked before further work. This is
  separate from the logged, panel-off benchmark windows.
- Use the corrected `screen-off-guard.py` for future runs. Work limits stop clients
  and remain latched, while the guard continues protecting the screen until explicitly
  stopped. A live short-deadline test verified it remained running and the panel stayed
  off beyond the deadline. Explicit termination also leaves the panel off.

## Final validation and cleanup

- The saved bridge completed successfully at **100% simulation speed** on the retained
  stack. The completion dialog confirms **Replays Disabled**. Evidence:
  `../../logs/2026-11-20-polybridge-performance/final-normal-speed-gameplay.png`.
- Original resolution/fullscreen preferences were restored: 2640x1188, fullscreen
  mode 1. Thirteen original display registry values were restored and two test-only
  window-size values removed. Graphics/replay preferences above remain saved; saved
  bridge progress was not replaced.
- Game and Steam exited with SIGTERM. Two orphan `winedevice.exe` services ignored
  normal shutdown; they were forcibly removed only after verifying their identities,
  parent 1, and absence of GPU device/DMA-BUF descriptors or Mesa driver mappings.
  No GPU client was forcibly killed. The resource checks are archived separately.
- Temporary uprobes, the private compositor and sleep inhibitor were removed/stopped.
  Final checks found no live benchmark clients or private display processes, no
  task-owned sleep inhibitors, and no NTSYNC/LLC test module loaded. Timer fallback
  remains loaded, with correct frequency reads on all eight CPUs after idle.
- GPU maximum remains 858 MHz; middle/big CPU minima are restored to 533/1040 MHz.
  Original Mesa 26.1.6-1 is verified installed. The optional limiter is not injected
  by the production wrapper.
- Panel is **DPMS Off / disabled**; both amplifier mute enums are 0 and Pulse sinks
  are muted at zero volume. A later read confirmed the panel remained off without
  the temporary guard running.
- No new GPU fault/timeout lines were found in the captured final-validation kernel
  log interval. This is not a sustained-play or all-driver stability certification.
- Machine-readable evidence: `results.json`, `excluded-runs.json`, `final-state.json`,
  `final-kernel-check.json`, and guard/self-test logs in the evidence directory above.

## Recovery

- Restore graphics/replay behavior through the game's Settings UI, using the original
  values above. Do not overwrite the whole profile: it contains saved progress and
  uses Odin serialization, not ordinary JSON.
- Close games and Wine before `sudo rmmod t2s_timer_fallback`. This restores direct
  EL0 counter access and therefore re-exposes the invalid frequency reads. Restore
  `/home/user/steam-exp/perf-bench/steam-phone.before-timer` to remove the Steam hook.
- No GPU clock maximum, voltage, thermal trip, firmware, or security policy was raised
  or changed. Temporary CPU minimum frequencies and affinity experiments were reverted.
- Audio remains muted by user request, including the hardware **Left AMP Mute** and
  **Right AMP Mute** controls set to `Muted` (enum value 0).
