# t2s-camd - HAL-free cameras as PipeWire sources (2026-11-16)

After every reboot, from the laptop: `../load-camera.sh` then `./deploy.sh`.
Apps (PipeWire camera portal / pipewiresrc) then see:
- "Front camera" (node t2s-camera-front): 3J1, 684x912 RGB (portrait, mirrored), ~20 fps.
- "Rear telephoto camera" (node t2s-camera-tele): GW2 mode1 7680x4320 -> 1080x1920 RGB, rails on while used.

How: t2s-camd (user session, libpipewire) publishes two Video/Source nodes (media.role Camera). When an app
starts one, it runs `sudo -n /tmp/cam/iscap ... -P 0 -O /dev/shm/t2s-cam-<name>.rgb` (continuous stream,
software debayer/AWB/brightness, 1/4 scale); each frame rename is seen via inotify and copied into a
PipeWire buffer. Stop: `sudo kill -TERM $(cat /dev/shm/t2s-cam-<name>.rgb.pid)` (iscap runs as root; the daemon
cannot signal sudo directly). One sensor at a time. Logs: /tmp/cam/logs/camd*.log.
- 51-t2s-hide-raw-camera-nodes.conf (~/.config/wireplumber/wireplumber.conf.d): disables the raw
  exynos-is / gdc V4L2 devices in WirePlumber so apps only list these two.
- pwgrab.c: test consumer (`pwgrab t2s-camera-front out.ppm 15`).
Pitfalls found: pw_loop_add_signal blocks INT/TERM and fork/exec inherits the mask (child must unblock);
sudo closes fds >= 3 (no pipe notification, hence inotify); GW2 rails held while the 2LD is the front's
aux make the 3J1 NACK on I2C (daemon drops the rails when tele stops).
Not persistent: everything lives in /tmp; main rear (2LD) and ultrawide (IMX563) need the ISP (3AA/DDK).

## Auto exposure (iscap `-E auto`, used by t2s-camd)
Per frame: green mean above black + saturated fraction (from the preview decimation). Every 3rd frame
(sensor latency) adjust over CIS I2C: exposure lines (0x0202) up to the 30 fps frame time, analog gain
(0x0204, 32 = 1x) to 4x, then frame length (0x0340) up to 3x (10 fps), then gain to 16x. Target green 110/959,
halves exposure when >2 % of pixels clip, 15 % deadband. Software brightness is only a trim (max 4x).
Log line every 30 frames in /tmp/cam/logs/camd-<cam>.log (expo ms, fps, again, register readback).
Indoors at night both sensors run at 100 ms / 16x / 10 fps; they are much less sensitive in these binned
VISION/stand-alone modes than the stock camera app suggests (no ISP denoise or digital gain).

## Autofocus (front only, iscap `-K 5`)
- AF actuators are AK737x (front 5-000c id 1, rear wide 13-000c id 0, tele 13-000f id 2), driven by the r16
  `is-actuator-ak737x.ko` (loaded by load-camera.sh; builtin_i2c_driver, cannot be unloaded). Lens moves via
  S_CTRL V4L2_CID_ACTUATOR_SET_POSITION (sensor base + 201, 12-bit 0..4095).
- Front quirk: its probe "fails" (-22, missing vendor_soft_landing_seqid, ret not reset) but registers the
  actuator anyway; its I2C pins (i2c-5 "on_i2c") are not always muxed by the driver -> actuator init NACK ->
  3J1 S_INPUT fails. `t2s_csis_clr` param `i2con` (echo 5) selects on_i2c; iscap -K 5 / -J 5 does it before
  every aux/sensor S_INPUT. With the actuator module loaded, ANY 3J1 open (front, or tele's aux) needs it.
- Algorithm: contrast AF on the 1/4-scale green, centre third, 2x2 block-averaged squared gradients /
  brightness^2; coarse sweep 0..4000 step 400, fine +-400 step 80, 2 frames settle + 2 averaged per step
  (~10 s at 10 fps in dim light). Refocus when sharpness < 50 % of the lock for 30 frames. Log: "AF:" lines.
- Tele: its actuator is not linked by the driver in this setup (GW2 has the OIS MCU, AF likely via MCU); no AF yet.

## Noise (2026-11-16)
Preview bins the full 4x4 block per output pixel (was 1 of 4 Bayer quads: 2x less noise) and applies a
chroma denoise (R-G, B-G averaged 3x3, luma untouched). A temporal filter was tried and removed: it ghosted at edges.
sensors still run 100 ms / 16x; expect grain. Processing reads the whole frame (fine at the 10 fps dim-light rate).
Hot/dead pixels: not damage. Dark current grows with sensor temperature (warms while streaming), amplified by
16x gain, 100 ms and the software scale; ~450 fixed ones recur at the same spots. The binning now does
defective pixel correction per colour in each 4x4 block (dpc_sum: one sample > DPC_T=40 beyond the next one
is clamped to it). Test 23:20: 1258/732 outliers in two Snapshot photos -> 324 with DPC (darker scene).

## Lag (2026-11-16 23:40)
Preview processing per frame (front 3648x2736 -> 684x912): 115 ms -> 17 ms, output unchanged:
cached ION VC0 buffers + DMA_BUF_IOCTL_SYNC around CPU reads (uncached reads were ~600 MB/s), 8 worker
threads pulling 8/16-row chunks from an atomic counter (fixed bands waited on the little cores), branch-free
DPC, render in destination order. Build: -O3 -march=armv8.2-a -lpthread. Log: "proc ... (sync bin render write)".
Remaining lag in dim light is the 10 fps AE floor (100 ms exposures), by design for noise.
