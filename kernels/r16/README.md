# r16 - camera enabled (FIMC-IS + sensor drivers)

- Status: BAD - phone does not boot (user report, 2026-11-15/16)
- Built: 2026-11-15 23:08 UTC, from r15
- Change: `drivers/media/platform/exynos/camera/Makefile` no longer blanked in `prepare()`.
  Adds modules: fimc-is, is-cis-{2ld,3j1,gh1,gw2,hi1336,hi847,hm1,hm3,imx258,imx563,imx616}, is-actuator-ak737x, is-flash-s2mpb02, is-device-eeprom, is-device-otprom (263 -> 279 modules).
- Patches: the full current set (see patches/), identical to r15 as far as known.
- Images: `boot.img.BOOTLOOPS`, `vendor_boot.img.BOOTLOOPS` (vendor_boot 35 MB vs 24 MB stock: all modules go in the ramdisk, so fimc-is loads at first boot)
- Suspected cause (unverified): fimc-is / sensor modules loaded from the vendor_boot ramdisk probe hardware (ISP, regulators, EEPROM, I2C) with no firmware/DT readiness and hang or panic before userspace. Camera hardware is untested on mainline-style userspace.
- APKBUILD in this folder is the exact file r16 was built from (camera dir not blanked).
- Do not re-flash. Lesson: never ship a big driver stack in the first-stage ramdisk; build it as a module in the rootfs only, load manually after boot.

- 2026-11-16: images (*.BOOTLOOPS) and the apk were moved to archive/not-working-2026-11-16/kernels/r16/ (never deleted).
