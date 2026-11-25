# haptics-vibra: vibration motor for GNOME Mobile / feedbackd

Status: **WORKING** (2026-11-16, user confirmed `fbcli -t 1000 -E phone-incoming-call`). Needs gcc, musl-dev, linux-headers, feedbackd on the phone.
Known risk: the first two boots after installing the firmware panicked (20 s task lockup, udevd stuck in an I2C read in cs40l2x_part_num_resolve, before any firmware use); the third booted fine. Cause unconfirmed, intermittent.

## What / why
GNOME Shell, the OSK and notifications use feedbackd, which can only drive an *input force-feedback device* tagged `FEEDBACKD_TYPE=vibra`.
The S21+ has a Cirrus CS40L25A haptic chip (i2c 0-0040) that the Samsung driver exposes only as `/sys/class/timed_output/vibrator/{enable,intensity}`,
so feedbackd sees no vibra today (`No vibra capable device found`). `t2s-vibrad` is a small uinput daemon that presents a FF device and translates
rumble/periodic effects to `intensity` + `enable <ms>` writes. The driver cannot do anything yet because its DSP firmware is not installed.

## Evidence it should work
- Hardware present and bound: `/var/log/dmesg` on the phone: `cs40l2x 0-0040: Cirrus Logic CS40L25A revision B1`, `[VIB] sec_vibrator_register done`.
- Hardware blocker is only the missing firmware: same log, `cs40l2x 0-0040: Direct firmware load for cs40l25a.wmfw failed with error -2`. `/lib/firmware` has no cs40l*.
  The module is loaded by udev from the rootfs at ~9.3 s (udevd starts 6.3 s), so firmware dropped into the rootfs `/lib/firmware` is found at the next boot; no initramfs rebuild or flash needed.
- Files the driver asks for (kernel source `drivers/vibrator/cs40l2x/cs40l2x-tables.c`, DT has no `dyn-f0-disable`, so all coeff files are required):
  `cs40l25a.wmfw`, `cs40l20.bin` (wavetable), `cs40l25a_exc.bin`, `cs40l25a_f0.bin`. All four exist only in `github.com/Exynos-2100/android_vendor_samsung_p3s` (S21 Ultra, same chip;
  the t2s repo does not ship them). 38224 + 8696 + 48 + 48 bytes. The two 48-byte files are per-model tuning: wrong values mean a weaker or different feel, not damage (chip has amp-short / over-temp protection).
- sysfs semantics checked in `drivers/vibrator/common/sec_vibrator.c`: `enable` = N ms (clamped to 10000, 0 = stop, hrtimer stops the motor by itself, so a dead daemon cannot leave it running),
  `intensity` 0..10000 (MAX_INTENSITY). The sysfs nodes exist today (`motor_type` reads `LINEAR_INDEX`, `intensity` 10000).
- feedbackd 0.8.10 source (`fbd-dev-vibra.c`, `fbd-feedback-manager.c`): picks any `input` device with udev property `FEEDBACKD_TYPE=vibra`, requires `FF_RUMBLE` and `FF_PERIODIC`, sets FF_GAIN 0xC000,
  uploads effects with `EVIOCSFF`, plays with `EV_FF value=1`, stops with `value=0`, erases with `EVIOCRMFF`. It also handles hot-plugged vibra devices. The default theme already has 16 Vibra feedbacks (button-pressed 12 ms etc.), so no theme file is needed.
- Laptop test (done): `t2s-vibrad` built with gcc -Wall -Wextra -Wshadow, created a real uinput device; `ftest` (mimics fbd-dev-vibra: caps probe, gain, rumble 100 ms, replay count 3, stop mid-effect, erase,
  periodic with 200 ms delay) produced the expected writes to a fake sysfs dir: pulses at intensity 4999 (50 % * gain 0.75 mapped onto 2000..10000), 2000 ms pulse cut by stop, periodic starting 200 ms after play, `enable=0` on SIGTERM.

## Files
- `t2s-vibrad.c` daemon (build on the phone with gcc, `-lc` only), `ftest.c` laptop test client (not deployed)
- `71-t2s-vibra.rules` udev: tags the device for feedbackd, group `feedbackd`, hides it from libinput
- `t2s-vibra.initd`, `t2s-vibra.confd` OpenRC service. `start_pre` refuses to run unless dmesg contains `cs40l2x 0-0040: Firmware revision` (driver booted the DSP), so it is inert without firmware
- `deploy.sh`, `rollback.sh`; deploy logic lives in `../_lib/t2s-deploy.sh` (sandbox-tested)

## Deploy (later, user present)
1. `features/haptics-vibra/deploy.sh stage1` : downloads the 4 firmware files from a pinned commit, verifies git blob hashes, pushes firmware + source + rule + service (not enabled), compiles `t2s-vibrad` on the phone. Safe at any time: nothing touches the driver until a reboot.
2. Reboot (user present, cannot be done under the current freeze). Check `dmesg | grep cs40l2x`: expect `Firmware revision`; a failure shows `Failed to request firmware`/I2C errors and nothing else happens.
3. `features/haptics-vibra/deploy.sh enable` : verifies the dmesg line, `rc-update add t2s-vibra default`, starts the service.
4. Restart feedbackd's user instance (log out/in or reboot) and test: `fbcli -t 1000 -E phone-incoming-call`, `fbcli -E button-pressed`; tap the OSK. If too weak: raise `-m` in `/etc/conf.d/t2s-vibra` (e.g. `-m 5000`).

## Risk
- Crash risk low: userspace only; firmware load is a normal I2C DSP download in an async worker; the hardware has protection. Worst case: the driver errors and haptics stay off.
- **Do not unbind/rebind the driver to load firmware live.** `cs40l2x_i2c_remove()` only calls `sec_vibrator_unregister()` when `vibe_init_success` is true, so a rebind after a failed first load would register the sysfs class twice and leave a stale `g_ddata`. Reboot instead. (Kernel fix, if ever wanted: call `sec_vibrator_unregister()` unconditionally in remove.)
- The firmware is the S21 Ultra's. If the buzz feels wrong, tune `-m` first; the `_exc`/`_f0` files cannot simply be dropped (the driver then never starts its DSP), they would have to be replaced with files from the stock t2s firmware.

## Rollback
`features/haptics-vibra/rollback.sh` (stops/disables the service, removes daemon, rule, firmware; restores any pre-existing file). The driver keeps its loaded DSP until the next reboot; removing the firmware returns to today's behaviour.

## Packaging later
`firmware-samsung-t2s` APKBUILD: add the four files to `/lib/firmware`; `device-samsung-t2s`: install `t2s-vibrad` to `/usr/libexec`, rule to `/usr/lib/udev/rules.d/71-t2s-vibra.rules`, initd/confd, add `rc-update add t2s-vibra default` in post-install, depends `feedbackd`.

## 2026-11-16 additions
- t2s-vibrad option `-l MIN_MS` (pulse floor; conf uses `-l 40`): feedbackd's button-pressed rumble is 7-12 ms and was not felt.
- Debug: add `-v` to T2S_VIBRA_ARGS and `error_log=/var/log/t2s-vibra.log` to the initd (both removed again).
- Do not restart t2s-vibra while feedbackd runs (see ../osk-haptics/README.md); kill feedbackd afterwards if you do.
