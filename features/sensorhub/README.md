# S21+ accelerometer and GNOME autorotation

## Recovery and startup fix (2026-11-18, r23)

- The guard had disabled the hub since November 17 after reporting that `lhd` exited.
  On a controlled retry the same error occurred, but the recorded PID was still running
  the Android loader and the MCU initialized successfully.
- Fixed process checks in `t2s-sensorhub-run.py`: the `env` and `chroot` launchers already
  contain the daemon path in their arguments, so startup must wait for the actual
  `linker64` executable before accepting `lhd`. Otherwise an empty cmdline during exec
  can be mistaken for daemon exit and permanently disable the hub.
- The bridge/tablet process checks now trust their live `Popen` handles during fork/exec.
  This also prevents duplicate tablet helpers, observed during the first recovery.
- Installed the fix, preserved guard evidence and the old supervisor under
  `/var/lib/t2s-sensorhub/reviewed-20261118-2303/`, and restarted the userspace service.
  No sensor module was unloaded and no reboot was performed.
- Verified one lhd, one bridge and one tablet helper; fresh `ready` at 23:05:41; cleared
  guard; both services started. A separate input-event reader received 233 fresh events
  over 10 seconds. The sensor proxy reported orientation `bottom-up`, and Mutter
  `PanelOrientationManaged=true`. Ambient light is detected; physical light response
  was not retested.
- User requested keeping rotation lock **on** and automatic brightness **off**. The hub
  is enabled for subsequent boots, but a cold boot of this fix remains unverified.
- Regression checks: `PYTHONDONTWRITEBYTECODE=1 python3 features/sensorhub/test_supervisor.py`
  (six tests). Install-bundle supervisor and its checksum were updated to match.
- Evidence: `../../ops/logs/2026-11-18-sensor-repair/`.

## Current state (2026-11-16 reinstall on kernel r22) - read this first

Installed on the fresh rootfs with `deploy-fresh.sh` (laptop; the same steps are phase5 of
[`../../install-bundle/`](../../install-bundle/README.md), which uses the prebuilt helpers and needs no compiler):
- `/usr/lib/t2s-sensorhub/`: `src/sensors_core.ko`, `src/broadcom-sensorhub.ko` (vermagic
  5.4.302-ProtonPlus-v6.1.0, match r19+), `bin/t2s-accel-bridge`, `bin/t2s-tablet-mode` (compiled ON the phone
  from `bridge/*.c` with a temporary `apk add --virtual .t2s-build gcc musl-dev linux-headers`, then `apk del
  .t2s-build`; the binaries are kept in `bin/`), `t2s-sensorhub-run.py`, `lhd/t2s-lhd-run.sh`.
- `/opt/t2s-android/`: bionic mini-root (GSI rp1a libs + linker64 from `blobs/gsi-rp1a/`, `lhd.noexec`, `lhd.conf`)
  **plus `data/{system/gps,gps/log,vendor/gps,etc}` (mode 777)**: without them lhd cannot create its `.lhd.lock`,
  prints "LHD Daemon Process is already running", exits, and the guard writes `disabled`.
- `/etc/init.d/t2s-sensorhub`, `/etc/conf.d/t2s-sensorhub` (T2S_SENSORHUB=yes); enabled in the default runlevel.

Verified: `rc-service t2s-sensorhub start` -> "Sensor MCU ready after 5.0s" -> 30 s stable samples ->
`/var/lib/t2s-sensorhub/ready`; rotation confirmed by the user. **Cold boot verified (2026-11-16 14:42):**
modules + lhd at uptime ~70-95 s, "Ready: live accelerometer and tablet mode available" ~94 s after boot, then the
supervisor restarts iio-sensor-proxy and GNOME shows the rotation toggle. Autorotate is therefore unavailable for
the first ~1.5 min; iio-sensor-proxy may show [failed] in rc-status until then. The 120 s MCU wait (below) holds.
Ambient light: [`light-proxy/README.md`](light-proxy/README.md) (now with the `T2S_LIGHT_SCALE` bias).
Guard: a failed start writes `/var/lib/t2s-sensorhub/disabled`; review `/var/log/t2s-sensorhub.log` and
`failed-*`, move `disabled` and `failed-*` into `reviewed-<date>/`, start again. Never rmmod the modules.
Suspend/resume with the hub loaded: still untested.

The sections below are the history of the first install (2026-11-15, before the reflash).

## Current result (2026-11-15)

Live autorotation works, confirmed by the user. The previous runtime-only
sensor setup was lost after reboot. Reactivated with explicit user approval:

1. Loaded the exact previously tested sensors_core.ko and
   broadcom-sensorhub.ko from /home/user/sh1 (kernel vermagic and SHA256
   match the saved build); broadcom probe pinned to CPU6 as before.
2. Started existing t2s-lhd-run.sh and t2s-accel-bridge --iio. Hub firmware
   initialized; LSM6DSO readings arrive through IIO and uinput.
3. Started iio-sensor-proxy. It detects the accelerometer and reports
   normal/right-up orientation changes.
4. GNOME initially had PanelOrientationManaged=false, hiding its native
   rotation switch. A separate uinput SW_TABLET_MODE device from
   bridge/t2s-tablet-mode.c fixes the phone's desktop-mode classification.
   PanelOrientationManaged=true, and user confirmed switch + rotation work.

No polkit or input permission policies changed. No reboot or module unload.
The sensor modules cannot safely be unloaded; reboot is needed to remove
those modules. Userspace bridge/tablet/lhd processes can be stopped.
Suspend/resume with this sensor hub remains unverified.

Live processes: /run/t2s-lhd.pid, /run/t2s-accel-bridge.pid,
/run/t2s-tablet-mode.pid. The supervisor and bridge use /usr/lib/t2s-sensorhub; lhd/tablet
processes were adopted from the successful manual activation. The old
verbose bridge log is /home/user/sh1/bridge-current.log; current service
output is /var/log/t2s-sensorhub.log.

## Startup service (installed and enabled)

- t2s-sensorhub-run.py: refuses kernel mismatches; loads matching modules
  if absent; adopts/runs lhd, bridge and tablet signal; supervises them.
  Boot guard keeps an inprogress marker until 30 seconds of stable
  processes and nonzero real acceleration samples. A failed/interrupted
  startup disables further startup attempts for manual review.
- t2s-sensorhub.initd: OpenRC supervised service, after t2s-dm/t2s-gpu/t2s-drm.
- t2s-sensorhub.confd: T2S_SENSORHUB switch.

Local Python/shell syntax checks pass. Guard behavior tested without
hardware: kernel mismatch leaves marker, next attempt records failure
and disables startup, further attempts stay disabled. Live service startup, child restart, and stable-data readiness passed.
Cold boot and suspend/resume have not been tested.

The user explicitly approved persistent installation after the initial
automatic review rejection. Installed under /usr/lib/t2s-sensorhub, with
/etc/init.d/t2s-sensorhub and /etc/conf.d/t2s-sensorhub; enabled in the
default runlevel. Service startup adopted the live lhd/tablet processes.
The manually started verbose bridge was stopped by its verified PID, and
the supervisor replaced it with the installed nonverbose copy.

Verified service status started, 30 seconds of stable real samples,
/var/lib/t2s-sensorhub/ready created, inprogress removed, and GNOME
PanelOrientationManaged=true with HasAccelerometer=true. The MCU-ready
check reads only the cached firmware revision before enabling the bridge.
No reboot was performed. The final MCU-readiness check passed against
live hardware; this added wait takes effect on the next service start.

Rollback of service: stop it and remove default-runlevel enablement; set
T2S_SENSORHUB=no. Archive its installed files if removal is wanted.
Do not rmmod the sensor modules. The boot guard stores evidence under
/var/lib/t2s-sensorhub; inspect failed-* and logs before clearing disabled.

## Ambient light added

See light-proxy/README.md. A native iio-sensor-proxy adapter now reads the
TMD4912 Samsung IIO records and exposes real lux to GNOME. User confirmed
brightness responds; automatic brightness enabled. Installed custom proxy
keeps the packaged binary and security policies intact. Autorotation
capability remains available; the user's rotation-lock setting is preserved.

## Recovery after startup failure (2026-11-15, 22:08 CET)

The 18:21 startup timed out waiting for MCU firmware. The subsequent supervised
attempt archived the incomplete marker and created `disabled`, blocking later
boots. No sensor modules or light proxy were active at diagnosis. The original
firmware timeout's cause remains unknown.

Recovery loaded the exact previously tested modules (matching the copies in
`/home/user/sh1`), with the Broadcom module pinned to CPU6, then started the
existing lhd launcher. Firmware reported `BR0124122600,BR0123101001`.
After reviewing the guard evidence, `disabled` was preserved as
`disabled-reviewed-20261115` (also copied to `reviewed-disabled-20261115`) and
the OpenRC supervisor was started. It adopted lhd and started the accelerometer,
tablet signal and custom light proxy. At 22:08:30 it passed 30 seconds of stable
real samples and cleared the incomplete-start marker. Both services report
started; the sensor hub remains enabled in the default runlevel.

Verified HasAccelerometer=true, HasAmbientLight=true, enable mask 513,
PanelOrientationManaged=true, and ambient-enabled=true. The owner confirmed
brightness responds to covering/uncovering the sensor after recovery. Rotation
lock was preserved. No reboot, module unload, firmware rebuild or partition
access was performed. Startup after another reboot remains unverified; this
recovery does not establish that the original firmware timeout is fixed.

## Cold-boot timeout fix (2026-11-15, 22:12 CET)

The next owner-initiated reboot captured the cause. Module/lhd startup began at
kernel uptime ~12.7s. The supervisor's 60-second wait expired around uptime 72s;
BBD reported ESW:READY at 73.97s and Sensors of MCU are ready at 74.94s.
Firmware revision subsequently read BR0124122600,BR0123101001. The hub was
healthy, but initialized a few seconds after the supervisor gave up and disabled
future attempts.

Changed t2s-sensorhub-run.py to wait up to 120 seconds using a monotonic deadline,
log elapsed readiness time, and fail immediately if lhd exits. The boot guard,
module checks and 30-second real-sample validation remain in place. Simulated
63-second initialization, 120-second timeout and daemon-exit checks passed.
Installed script backup:
/usr/lib/t2s-sensorhub/t2s-sensorhub-run.py.before-timeout-fix.
Preserved this boot's disabled marker as disabled-reviewed-20261115-2212 and
started the corrected service, adopting the already initialized lhd.

Another cold boot is needed to validate the longer wait end to end. No reboot
was issued during this fix. Rollback: restore the backed-up supervisor script;
this restores the old 60-second timeout too.

## Rotation toggle discovery fix (2026-11-15, 22:16 CET)

After this boot's hub recovery, HasAccelerometer was true but Mutter's
PanelOrientationManaged was false, hiding the native rotation toggle. The
virtual tablet switch was present and on, and GNOME had opened its event device.
A temporary one-second delay in the tablet helper did not restore the flag;
that change was reverted. Restarting iio-sensor-proxy restored
PanelOrientationManaged=true, and the owner confirmed the toggle reappeared.

The supervisor now settles udev and restarts iio-sensor-proxy after the
30-second real-sample validation, refreshing discovery after the accelerometer
and tablet devices exist. It no longer merely starts an already-running proxy
before validation. Installed and Python syntax checked; backup:
/usr/lib/t2s-sensorhub/t2s-sensorhub-run.py.before-proxy-order.
The restored live capability was verified; the revised sequence takes effect
at the next supervisor start and still needs reboot verification. Orientation
lock preference was preserved.
