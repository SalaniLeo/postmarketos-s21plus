# HAL-free raw capture (FIMC-IS / Pablo v9_1_0) - state 2026-11-16 22:05

Status: milestone 1 REACHED (22:00). 3J1 front, 3648x2736 RAW10, VC0 buffers come back without the
error flag, fully written, with real (very dark: night, 0 lux) scene data. No crash.

## DMA abort root cause and fix (2026-11-16 evening)
- `/sys/bus/platform/devices/*.is_sensor*/power/runtime_status` = `error`. At module load each
  `is_sensor_runtime_resume` fails: `csi_s_power: wdma_mod is NULL` (-19), the camif-wdma-module device
  probes after the sensors. The runtime-PM error is sticky, so resume never runs again: no csi s_power(1),
  `CSIS_CMN_DMA_CTRL.IP_PROCESSING` (WDMA Q-channel clock) stays 0, no sensor iclk_on. DMA writes one
  256 B burst, then aborts every frame (ABORT_DONE -> csi_err_check requests a new abort -> loop).
- Fix: `../csis-clr/t2s_csis_clr.ko`, `echo 1 > /sys/module/t2s_csis_clr/parameters/rpmfix` with the camera
  closed: `pm_runtime_set_suspended()` on each errored is_sensor device (5.4 clears runtime_error).
  `load-camera.sh` does it. After that the stream-on SFR dump shows `CSIS_CMN_DMA_CTRL = 0x2`.
  (The module's `poke` param reads / W1C-clears WDMA0 INT_SRC at 0x17099408: debug only, not needed.)
- Pixel format: CSIS `U10BIT_PACK` is an LSB-first 10-bit bitstream (4 px in 5 bytes, little-endian 40-bit
  word), NOT MIPI RAW10 byte order. `raw2png.py` decodes it. Black level 64.
- Exposure / gain without DDK (no AE; default coarse 256 of fll 2864 lines, again 0x20 = 1x):
  - `-G again,dgain` uses V4L2_CID_SENSOR_SET_ANALOG_GAIN / DIGITAL_GAIN (+18/+19, 1000 = 1x): safe path
    (default case -> sensor_module_s_ctrl). NEVER use SET_AE_TARGET (+1), SET_SHUTTER (+12), SET_GAIN (+13):
    is-video-sensor calls CALL_MOPS on module->ops, which is NULL for these modules -> NULL deref panic.
  - `-E lines` writes CIS reg 0x0202 (coarse integration) over /dev/i2c-12 addr 0x10 (3J1) before S_STREAM;
    `-E -1` = fll - 4 (~33 ms at 30 fps). Logs 0x0340 fll, 0x0202, 0x0204.
- Results (frames/, logs/s9*): s9a default expo: black (mean 63.8). s9b 16x+4x gain: noise only.
  s9c max expo 1x: mean 64.1. s9d max expo + 16x: mean 66.2, row corr 0.17, visible structure -> h_1.png.
  Scene was dark (21:55 local, light sensor 0 lux earlier).
- 22:13 lit room (logs d1-d4, frames d_*, k_1, m_1): recognisable image (frames/m_1.png, -E -1 -G 8000,1000).
  Exposure and gain scale linearly (256 -> 2860 lines ~8x, 8x again ~7x). 3J1 is weak at 1x/33 ms
  (~1 count over black indoors): use ~8x analog gain indoors. Colour is washed out (no CCM/LSC/WB yet).

Older status (before the fix): the full ioctl sequence worked up to a streaming sensor but every frame
ended with CSIS_ERR_DMA_ABORT_DONE; two panics on stage 7 (crash-2, crash-3), see below.

## Files
- `iscap.c` - capture tool (C, built on the phone with `gcc -O1 -Wall -Imeta -o /tmp/cam/iscap iscap.c`).
  Stage-limited (`-S 1..7`). Stage 7 now uses kernel-bounded "instant" streaming (NOT run yet, see Next step).
- `probe.c` - prints camera2_shot_ext layout and ION heaps (read-only).
- `meta/` - userspace copy of `vendor/mcd/v9_1_0/is-metadata-vendor.h`, `include/is-common-enum.h`,
  `include/uapi/linux/ion.h` from the Proton tree, plus stub `is-config.h` / `is-framemgr.h`.
- `raw2png.py` - CSIS RAW10 (LSB-first pack) -> half-res PNG (numpy only).
- `frames/` - raw frames + h_1.png from the 22:00 runs (s9a f_0, s9b g_0, s9c e_*, s9d h_1).
- `run.sh` - phone wrapper: sync, `dmesg -c` before, run, save dmesg (`/tmp/cam/logs`, lost on reboot).
- `logs/stages-excerpt.log` - camera lines from the kernel log streams (boot 1 and 2).
- `logs/streamon-sfr-dump-nonzero.log` - non-zero CSIS SFRs at stream on (debug_csi=1, run 3).
- `crash-1/`, `crash-2/` - pstore (console-ramoops, dmesg-ramoops) + `kmsg-excerpt.log`.
- `crash-3/` - `kmsg-excerpt.log` only (pstore was empty after that reboot).

## Facts from the driver source (Proton drivers/media/platform/exynos/camera)
- CONFIG_USE_SENSOR_GROUP=y. Sensor node `/dev/video(101+dev)` is an M2M LEADER (OUTPUT_MPLANE);
  VC nodes `/dev/video(210+4*dev+vc)` are CAPTURE_MPLANE. Node names `exynos-is-ssdevice_idvcN` are a
  stringify bug; 210 = SS0VC0 (IS_VIDEO_SS0VC0_NUM 110 + 100).
- Memory: vb2_dma_sg; plane kmap/dvaddr use `dma_buf_get(m.fd)` -> DMABUF only (MMAP would break).
  ION (`/dev/ion`, GKI ABI): heap `ion_system_heap` id 0 works. No /dev/dma_heap.
- 2 planes per buffer: image + meta (SIZE_OF_META_PLANE = 56 KiB, META_ITF_VER_20192003).
  Leader meta = `camera2_shot_ext` (47960 B), `shot.magicNumber` at +47952 must be
  SHOT_MAGIC_NUMBER = 0x56789234 (v9_1_0; older HALs used 0x23456789). `node_group` at +88.
- ENABLE_LOGICAL_VIDEO_NODE: if `node_group.leader.request` != 0 the driver copies
  `capture[n].buf.m.planes` from user space and BUG()s on bad lengths. We set leader.request = 0
  (skips that path); VC0 still gets tagged via `capture[0] = {vid 110+4*dev, request 1}`.
- Stand-alone sensor ("sensor driving", no ischain/DDK): S_INPUT scenario not NORMAL(0)/STANDBY(5)
  sets IS_SENSOR_STAND_ALONE; `is_devicemgr_binding` force-opens an ischain struct and
  `is_groupmgr_start` replaces `is_ischain_start_wrap`. Scenario also selects the DT power table.
- S_INPUT bits: scenario<<26 | stream<<24 | position<<16 | vindex<<8 | intype<<4 | leader.
- Mode selection (`is_sensor_g_mode`): V4L2_CID_IS_S_SENSOR_SIZE (w<<16|h) + framerate (default 30)
  + V4L2_CID_SENSOR_SET_EXTENDEDMODE (ex_mode). Must be set before S_FMT on the sensor node.
- Every 2LD (and IMX563) mode has `votf = 1`: sensor S_FMT sets IS_GROUP_VOTF_OUTPUT and STREAMON
  (back_start) then needs a 3AA group (`group->next`) for VOTF registration. Stand-alone 2LD cannot
  stream; it needs the ischain (3AA) path, i.e. the DDK. Modes with votf=0: GW2 mode0/1 (9248x6936@15,
  7680x4320@30), 3J1 mode16 (3648x2736@30, ex_mode 7 = EX_PDSTAT_OFF).
- FIMC_BUG() is a logged `return -EINVAL` (USE_FIMC_BUG), not BUG_ON.

## Sequence used (3J1 front, the one that streams)
1. open `/dev/video101` (2LD, aux), S_INPUT 0x04006e11 (VISION, pos 0, vindex 110, leader). Held open.
2. open `/dev/video102` (3J1) then `/dev/video214` (VC0), O_RDWR|O_NONBLOCK; sensor fd dup'ed to 60
   so process exit closes VC0 first.
3. S_INPUT 0x04017211 (scenario 1 VISION, stream 0, position 1 FRONT, vindex 114, intype 1, leader 1).
4. S_CTRL SET_EXTENDEDMODE (0x9a3015) = 7; S_CTRL IS_S_SENSOR_SIZE (0x9a1045) = 0x0e400ab0.
5. S_FMT sensor OUTPUT_MPLANE pBAA (SBGGR10P) 64x64 (leader image plane is never written);
   S_FMT vc0 CAPTURE_MPLANE pBAA 3648x2736 (stride 4560, 12476160 B). Sleep 300 ms (CIS mode work).
6. REQBUFS 3 DMABUF on both; ION buffers (image + 56 KiB meta) per buffer; VC0 image filled 0xA5.
   Leader meta: magic 0x56789234, ctl/dm.request.frameCount = i+1, leader.vid 2, leader.request 0, capture[0] = {vid 114, request 1}.
7. STREAMON vc0, STREAMON sensor (before any QBUF: group semaphores are set in is_group_start).
8. QBUF vc0 x3, QBUF sensor x3 (first shot is applied before stream on).
9. S_CTRL IS_S_STREAM (0x9a100e) = 1 -> is_sensor_front_start -> CSIS stream on + CIS stream on.

## Results
| step | 3J1 front (dev 1) | 2LD rear wide (dev 0) | GW2 rear tele (dev 2) |
|---|---|---|---|
| open/close | ok | ok | ok (QUERYCAP gives a v4l_querycap WARN: dropped) |
| S_INPUT VISION | ok, CIS Rev 0xA2, module init ok | ok, Rev 0xA301 "GF sample" | FAIL: I2C NACK; VISION table lacks S2MPB02_BUCK2 + VDDIO_1.8V_CAM |
| S_FMT / mode | mode 16 selected, "VOTF master path is clear" | not tried (all modes votf=1) | - |
| REQBUFS/ION | ok | - | - |
| STREAMON (back_start) | ok ("bufs 03, init 1, sync 2") | - | - |
| QBUF / first shot | ok (VC0 DMA armed, dva 0x16200000) | - | - |
| S_STREAM on | crash-1 alone; with aux 2LD: sensor streams | - | - |
| frames | F1..F10 at 30 fps, each CSIS_ERR_DMA_ABORT_DONE on VC0 | - | - |

Key log (run 2, `crash-2/kmsg-excerpt.log`):
```
[@][1][CSI0] settle(3648x2736@30) = 9, speed(1807 Mbps), 4 lane, potf(0), otf_batch(1), hw_fcount(0)
[@][1][CSI0][VC0] VOTF off, DMA format(2b) (size: 3648, 2736)
[@][1]sensor_3j1_cis_stream_on
[@][1][CSI0][VC0][F1] DMA on [2/1/0]
[@][1][ERR]csi_err_print:1242:[CSI0][DMA0][VC0][F1] Occurred the CSIS_ERR_DMA_ABORT_DONE(ID 16)
[@][1][G:SS1][F1][ERR] NDONE(0, E3)
... same for F2..F10 ...
[@][ERR]csi_err_handle:1372:Checking ESD : csi->error_count = 10, vblank_count = 10, tasklet_csis_end_count = 10
PABLO-IS CLOCK DUMP -> fault
```
No other CSIS/DMA error precedes the first abort. `csi_err_check` requests a DMA abort on the first
error of a frame and ABORT_DONE itself counts as an error, so after one abort it repeats every frame.
The origin of the first abort in F1 is not known (not a test pattern: CSIS_CMN_TEST_PATTERN_ON bit31=0).
The VC0 buffer content was never read (phone crashed first), so it is unknown whether any lines landed.

## Crashes (panic_on_oops=1; phone back after ~60 s each time)
- crash-1 (stage 7, 3J1 alone): NULL deref 0x1910 in `is_hw_dvfs_get_scenario_param+0x3e4`
  (inlined `is_hw_dvfs_get_hf` -> `is_itf_g_param(ischain, NULL, PARAM_MCS_OUTPUT5)`; the never-opened
  ischain has `is_region == NULL`). Path: S_STREAM -> is_sensor_front_start (stand-alone DVFS) ->
  is_dvfs_sel_external -> is_hw_dvfs_get_ext_scenario. Only reached when `param->num == SINGLE`.
  Workaround (verified, run 2/3): keep a second sensor S_INPUT'ed (`-a 0,0`) so core->sensor_map has
  REAR|FRONT -> face PIP, num DUAL -> get_hf returns early; ext scenario then fails cleanly (-EINVAL).
- crash-2 (stage 7, 3J1 + aux): after 10 consecutive error frames `csi_err_handle` schedules
  `wq_func_print_clk` -> `exynos991_is_print_clk` -> `clk_get_rate` -> `cmupmucal ra_recalc_rate`
  -> fault reading 0xffffffc017888600 (kernel panic). The tool never sent S_STREAM off; most likely it
  blocked in DQBUF on the leader (fds were blocking; tool output lost with /tmp).
- crash-3 (same step): fixed blocking (O_NONBLOCK, 150 ms deadline) but the loop read and saved the
  12.5 MB uncached error buffer before stopping, so S_STREAM off came after F10 -> same clock-dump
  fault (synchronous external abort at 0xffffffc017888600). Second crash of the same step: testing stopped.

## Next step (updated 2026-11-16 22:05)
Working command (after load-camera.sh, which applies rpmfix):
`sudo sh /tmp/cam/run.sh tag -a 0,0 -d 1 -p 1 -W 3648 -H 2736 -x 7 -S 7 -I 3 -E -1 -G 4000,1000 -o /tmp/cam/x`
then on the laptop `python3 -I raw2png.py x_1.raw x_1.png 3648 2736 4560`.
1. Retest in daylight to confirm a recognisable image and the Bayer order (BGGR assumed).
2. Longer streams: frames now complete without error, so the 10-error ESD clock-dump trap should not
   fire; still keep -I bounded until a normal stream has been verified.
3. 2LD (rear wide, the real target) needs the ischain: open 3AA leader (/dev/video110), S_INPUT -> DDK
   (is_lib.bin) load, sensor in NORMAL scenario with VOTF into 3AA. Riskier milestone-2 path.
4. GW2 stand-alone would need its normal rails: powering 2LD (VISION) first gives BUCK2 + VDDIO_1.8V_CAM
   via regulator refcount; untested.
5. Proper fix for the probe-order bug (instead of rpmfix): make the is_sensor devices defer or retry
   csi s_power when wdma_mod is NULL (needs a rebuilt fimc-is).

## Live preview (2026-11-16 22:30, works)
`camview.sh [secs] [again]` on the phone as user (copy iscap.c, camview.py, camview.sh to /tmp/cam; build
`gcc -O2 -Wall -Imeta -o iscap iscap.c -lm`). iscap `-P secs` streams continuously (S_STREAM 1, requeues leader +
VC0), 912x684 RGB to /dev/shm/t2s-cam.rgb, GTK4 viewer shows it. ~20 fps, 1 error frame at start, no crash
(2+ min runs). Software AWB/brightness; fixed sensor expo (-E -1) and gain (default 8x). 3J1 bayer = GRBG
(cis bayer_order GR_BG). Orientation for portrait: -R 90 -M 1 (defaults). Stops itself on 2 consecutive error frames.

## Rear GW2 (tele) attempt 2026-11-16 22:20
- GW2 VISION power table lacks S2MPB02_BUCK2 + VDDIO_1.8V_CAM; 2LD cannot be the aux (shares pin gpg1-0).
  `t2s_csis_clr` param `rails` (echo 1) holds both rails via regulator_get(NULL, name); aux = 3J1 (`-a 1,1`).
  Then GW2 S_INPUT works (Rev 0xA300). Harmless WARN "unbalanced disables for S2MPB02_BUCK2" when 3J1 powers off.
- GW2 modes: only mode0 (9248x6936@15, VC1 out nothing) and mode1 (7680x4320@30, VC1 TAILPDAF internal) have votf=0.
  Mode 4 etc. fail STREAMON (VOTF register, no 3AA group). Mode match needs fps <= mode fps (default request 30).
- crash-4: mode1 bounded stream -> CSIS3 VC0/VC1 DMA_OTF_OVERLAP, SysMMU fault, then fimc-is is_fault_handler
  register dump hit a synchronous external abort -> panic, auto reboot ~2 min. Suspect VC1 TAILPDAF internal buffer.
  Next candidate: mode0 (no PDAF DMA, same shape as working 3J1 mode16), needs framerate 15 via S_PARM.
- crash-4 ROOT CAUSE (confirmed 22:35, run g5 with oversized buffers): the GW2 path writes VC0 as 16-bit LE
  unpacked RAW10 even when pBAA is requested; with the packed stride (9600) each 15360-byte line overlaps the
  next and the last line ends 5760 B past the buffer end -> unmapped IOVA -> SysMMU fault -> is_fault_handler
  memlog dump reads the powered-off 3AA block -> SError panic. Fix: GW2 needs `-F 16` (stride 15360);
  iscap now always allocates 16 lines of slack and reports the last written byte (0xA5 fill scan).
- g6: GW2 mode1 `-F 16` 7680x4320, error-free frame, last byte == expected end. Frame black (~64): rear lens
  was probably facing the table. Command:
  `run.sh tag -a 1,1 -d 2 -p 2 -W 7680 -H 4320 -F 16 -S 7 -I 2 -E -1 -B 11 -A 0x2d -G 8000,1000 -n 2 -o /tmp/cam/s`
  (rails on first: `echo 1 > /sys/module/t2s_csis_clr/parameters/rails`). raw2png.py decodes 16-bit when stride >= 2*W.
- g7 22:40: first REAR photo, GW2 tele 7680x4320 (frames/gw2_g7.png): desk + keyboard, sharp, recognisable.
  Green cast in the quick conversion (gray-world WB only, no CCM/LSC); Bayer GRBG assumed from the cis driver.
