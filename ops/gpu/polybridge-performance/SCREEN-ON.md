# Live screen-on frame profile - 2026-11-20

The main measured delay is in the game's GPU/presentation pipeline, rather than
the phone's CPU display copy. No game, graphics, clock, cooling or security settings
were changed. The app was neither paused nor restarted for this capture.

## Settings observed

| Setting | Value |
|---|---|
| Game window / resolution preference | 2400x1080, fullscreen |
| Panel mode | 1080x2400 at nominal 120 Hz, landscape transform, scale 1 |
| Shadows | Very High (`4`) |
| Anti-aliasing | Extreme Quality (`4`) |
| Replays | Off |
| VSync | On |
| Bloom / colour grading / vehicle lights | All on |
| Steam overlay | Loaded in the game |
| Gallium HUD | `fps,cpu,GPU-load` |
| Graphics stack | Mesa 26.1.6-1 Panfrost, Proton ARM64 / WineD3D |

These are the user's current higher-quality settings, not the earlier Medium/Default
headless preset. The native render size contains 2.81 times as many pixels as 1280x720.
The previous headless rate therefore is not an equivalent comparison.

## Where time goes

Five-second observation of the user's existing workload, without changing its scene
or settings: **8.92 GLX submissions/s** and **8.88 driver flip completions/s**.

| Measured span | Median | p95 | Samples |
|---|---:|---:|---:|
| Game interval between swap submissions | 112.89 ms | 127.11 ms | 44 |
| `glXSwapBuffers` call elapsed time | 90.55 ms | 97.82 ms | 44 |
| CPU execution within that swap call | 0.64 ms | 1.09 ms | 44 |
| Swap call off-CPU time | 89.93 ms | 97.28 ms | 44 |
| Four parallel phone copy strips, first start to last end | 2.74 ms | 6.33 ms | 45 groups |
| Phone send worker elapsed time, including panel wait | 7.65 ms | 9.45 ms | 45 |
| First copy-strip start through associated send completion | 10.71 ms | 12.16 ms | 45 |

- Spans overlap across pipeline stages/frames. **Do not add these rows.** Swap elapsed
  time is mostly waiting rather than CPU work; its exact internal GL/X11 wait site is
  not isolated by the entry/return probes alone.
- The fragment-slot hardware-fence timeline had at least one fence outstanding for
  **90.8%** of the window; vertex/tiler was **6.3%**. This is not shader-core utilization.
- Correlating same-CPU synchronous hardware-fence completion callbacks with scheduler
  job owners attributes approximately **95% of fragment-fence lifetime** to the game.
  Steam's webhelper accounts for about 0.4%, GNOME about 1.5%; some boundary intervals
  cannot be attributed. The prepared r23 scheduler/Panfrost sources establish the
  callback relationship. Hardware sequence numbers were not assumed equal to job IDs.
- The game's software GPU jobs had 148 ms median enqueue-to-completion latency. That
  includes queueing and spans multiple in-flight frames; it is not an additional
  148 ms execution cost to add to each frame.
- Together, the long off-CPU swap calls and heavily occupied game fragment queue point
  to GPU-side work/backpressure. Native resolution plus Very High/Extreme settings are
  likely contributors. No setting-by-setting A/B was performed, so the cost of each
  individual effect, shader pass, or GPU unit remains unknown.
- The measured copy/send path is material, but removing its approximately 11 ms span
  would not remove the roughly 90 ms swap wait by itself.

## The HUD does not provide the requested GPU-load counter

The actual launch log repeatedly contains:

```
gallium_hud: unknown driver query 'GPU-load'
```

The requested counter is unsupported in this stack. An apparent 20% reading cannot
be taken as this HUD proving 80% spare GPU capacity. The separate CPU HUD counter is
enabled; identifying a particular visible number without looking at the phone would
be an inference. No phone screenshot or consent portal was used.

## CPU, temperature and memory

- The game consumed approximately **99% of one CPU** in aggregate, distributed across
  threads: main thread 35%, WineD3D command thread 21%, Unity graphics worker 16%, and
  smaller workers. Whole-system sampling found about **74% idle** across eight CPUs.
  There is no evidence of all CPU cores being saturated.
- CPU thermal cooling was active before capture. The middle cluster's maximum was
  **1.976 GHz versus its advertised 2.6 GHz**; little/big cooling states were also
  nonzero. Current clock alone was not used as proof of throttling.
- During the capture, GPU temperature was approximately **81 C**; CPU sensors reached
  **86-87 C** and battery was **43.4 C**. GPU frequency remained **858 MHz**, memory
  bus request **3172000 kHz**. No cooling limits or clocks were overridden.
- The initial longer profiler attempt stopped immediately at its conservative
  benchmark temperature guard. The final capture was limited to five seconds of
  observing the already-running workload; it generated no game workload.
- Around 1 GiB was available, with approximately 1.2-1.3 GiB swap occupied. Reclaim
  (`kswapd0`) was active. The private trace buffers themselves allocated 64 MiB and
  can contribute to reclaim, so this observation is not proof of a game memory leak
  or a basis for RAM tuning. The game's Player.log did not grow during the sample;
  its old touch-API errors were not a live logging flood in this window.

## Integrity, cleanup and current state

- 5.062 seconds; **141,020 trace events**; zero malformed lines and zero per-CPU ring
  overruns, commit overruns or dropped events. CPU sampling reported zero lost samples.
- Kernel instruction symbols were restricted by the existing security configuration.
  It was left unchanged. Workqueue names and scheduler switch intervals supplied the
  copy/send timing and CPU-residency measurements instead.
- Temporary private trace instance and both swap probes were removed. Global tracing
  configuration matched its pre-capture values. Saved game settings matched before
  and after capture and again at the final check.
- The screen remained **On**. The game had exited by the later final check; Steam
  remained open. The profiler sent no stop/restart commands to the game. The reason
  for its later exit is unconfirmed; the inspected guard-log tail did not record a
  thermal shutdown and the checked kernel log showed no GPU fault/OOM line.
- This is a short, hot-state, user-controlled observation, not a controlled benchmark
  or optical measurement of physical presentation. A cooler repeat and isolated
  graphics-setting comparisons would be needed to quantify each quality tradeoff.

Evidence: `../../logs/2026-11-20-polybridge-screen-on/`, including `summary.json`,
`capture.json`, `events.trace`, CPU reports, `current-settings.json`, and
`hud-diagnostics.txt`. Tools: `capture-live.py`, `analyze-live.py`.
