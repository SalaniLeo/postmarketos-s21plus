# Camera (FIMC-IS) bring-up on r22 - state 2026-11-16 22:05

Status: driver LOADS and PROBES on the running r22 kernel (no reflash). FIRST RAW FRAMES captured HAL-free
from the 3J1 front sensor (3648x2736 RAW10, error-free, real but dark scene). See capture/README.md.
Key fix: sticky runtime-PM error on the is_sensor devices (probe order) -> `csis-clr/t2s_csis_clr.ko` rpmfix,
applied by load-camera.sh.

## What works (verified on the phone)
- `t2s_mcd_shim.ko` (mcd-shim/, VERIFY.md): re-exports `sec_has_mcd_type_{rsu,usu,usuv1,usuv2,usuv3}`, which r22 trimmed
  (CONFIG_TRIM_UNUSED_KSYMS). CRCs equal the ones the r16 camera modules expect. Returns usu=true, rest false (T2S).
- r16 camera modules (modules-r16/, from the archived r16 apk; r16 and r22 configs differ only in CONFIG_CAMERA_FLASH_KTD2692_OBJ)
  load with the shim: `fimc-is` (`is_probe:end`), `is-cis-2ld/3j1/gw2/imx563` (all `cis_*_probe done`). Phone stable.
- open/close of /dev/video101 (exynos-is-ss0, rear 2LD): CSIS/OIS MCU power up and down cleanly
  (only error: OIS MCU firmware request timed out, before is_mcu_fw.bin was staged).
- open/close of /dev/video110 (exynos-is-30s, 3AA0): fine; the ischain (and the DDK library load) is NOT opened by a plain open.

## Load procedure (after every reboot: modules live in /tmp, nothing autoloads)
`./load-camera.sh` from the laptop. Idempotent. It also: keeps udev v4l_id away from exynos-is nodes and locks them to root
(overrides in /run, gone after reboot), stops wireplumber/pipewire (session) and t2s-torch (fimc-is claims the torch pin gpg0-4),
sets printk 8, saves pstore to /tmp/pstore-before once.

## Firmware staged in /lib/firmware (manifest /var/lib/t2s-features/camera-fw.files)
From github Exynos-2100/android_vendor_samsung_p3s @469905d3 (git blob hashes verified; copies in vendor-fw/):
is_lib.bin (E2100 build 2023-08-07, E2100QH01DM), is_rta.bin, is_mcu_fw.bin, setfile_2ld.bin, setfile_3j1.bin,
setfile_gw2.bin, setfile_imx563.bin. Removal: `xargs rm -f < /var/lib/t2s-features/camera-fw.files` on the phone.
The stock super partition (sda28) no longer holds Android vendor: it contains the pmOS boot files.

## Findings
- r16 no-boot was most likely the vendor_boot ramdisk exceeding 15 MiB (0x213afa4 > 0xF00000, overlaps DTB at 0x11f00000),
  not the camera driver. Never put camera modules in vendor_boot; check ramdisk_size before any flash.
- udev v4l_id opening every exynos-is node is a known boot problem on other downstream Exynos pmOS ports
  (they ship postmarketos-base-downstream-disable-udev-v4l). Needed permanently if the camera is ever loaded at boot.
- Hardware power-up happens at open(); ISP + DDK (is_lib.bin) load at ischain open (S_INPUT path on a 3AA leader node).
- No media controller in the driver, so libcamera cannot use it. Raw Bayer via sensor/VC nodes may work without the DDK
  but needs the Samsung HAL ioctl sequence (S_INPUT bit encoding, extra camera2_shot meta plane, magic 0x23456789 in old HALs).
- Nobody found online has done HAL-free capture on this driver; working Exynos cameras on Linux phones (A50 UT, A51 Sailfish)
  all use the Android vendor HAL via libhybris.

## Next step (when resumed) - updated 2026-11-16 17:45
HAL-free capture attempt: see `capture/README.md` (tool `capture/iscap.c`, logs, crash-1..3).
- Outcome: milestone 1 (raw frame) NOT reached. Stand-alone sensor mode (S_INPUT scenario VISION, no DDK)
  works up to streaming for the 3J1 front sensor: CSIS gets frames at 30 fps into our ION/DMABUF VC0
  buffer, but every frame ends with CSIS_ERR_DMA_ABORT_DONE (first abort source unknown).
- 2LD (rear wide) cannot stream stand-alone: all its DT modes have votf=1 (needs a 3AA consumer = ischain/DDK).
  GW2 VISION power table is incomplete (I2C NACK). 3J1 mode16 (ex_mode 7) is the only clean stand-alone mode.
- 3 kernel panics, all at stage 7 (S_STREAM): crash-1 stand-alone DVFS NULL deref (workaround: hold a second
  sensor S_INPUT'ed, `-a 0,0`); crash-2/3 ESD clock dump after 10 error frames (cmupmucal fault).
  Testing stopped after the second crash of the same step.
- 17:41-17:50: kernel-bounded "instant" stream (-I 3) run twice (logs/s7c, s7d): no panic, but VC0 still all 0xA5.
- 21:55-22:05: DMA abort root cause = is_sensor runtime-PM stuck in error since module load (csi s_power never
  ran, WDMA IP_PROCESSING=0). rpmfix -> frames complete. Manual exposure via CIS I2C (bus 12) + analog gain CID.
  Next: daylight retest, then 2LD via the 3AA/ischain (DDK) path.

## csis-clr/
`t2s_csis_clr.ko` (built like mcd-shim, CRCs checked against r22-versions.tsv): params `rpmfix` (clear sticky
runtime-PM error on *.is_sensor*, camera closed) and `poke` (read / W1C WDMA0 INT_SRC, camera open only).

## Other files here
BUILD.md, prepare*.py/log, config-*.json, modules-r22/ (empty): two failed attempts to rebuild camera modules from source
(not needed now that the shim works).
