# Userspace step 4: sensor hub + autorotate (2026-11-16, verified live, USER CONFIRMED rotation works; cold boot verified, see below)

Series: [01 device](01-device-package.md) | [02 GNOME/GDM](02-gnome-gdm.md) ([.sh](02-gnome-gdm.sh), [03 fixes](03-gnome-fixes.sh)) | [04 sensors](04-sensors.md) | [05 light/Flatpak](05-light-flatpak.md) | [06 audio](06-audio-silent.md) | [07 quick settings](07-quick-settings.md). Automated, with all fixes: [install-bundle](../../install-bundle/README.md) (`install.sh phase5`).

Install: `features/sensorhub/deploy-fresh.sh` (laptop). It copies to the phone:
- `/usr/lib/t2s-sensorhub/`: sensors_core.ko, broadcom-sensorhub.ko (vermagic 5.4.302-ProtonPlus-v6.1.0, match r19+), t2s-accel-bridge + t2s-tablet-mode (`features/sensorhub/bin/`, compiled ON the phone with a temporary `apk add --virtual .t2s-build gcc musl-dev linux-headers`), t2s-sensorhub-run.py, t2s-lhd-run.sh
- `/opt/t2s-android/`: bionic mini-root for the closed Broadcom `lhd` daemon (GSI libs + lhd.noexec + lhd.conf), PLUS `data/{system/gps,gps/log,vendor/gps,etc}` (777): without /data, lhd cannot flock its .lhd.lock and prints "LHD Daemon Process is already running" and exits, so the boot guard marks the start failed and writes `disabled`.
- `/etc/init.d/t2s-sensorhub`, `/etc/conf.d/t2s-sensorhub` (T2S_SENSORHUB=yes).
Start: `sudo rc-service t2s-sensorhub start` -> "Sensor MCU ready after 5.0s" -> 30 s stable samples -> `/var/lib/t2s-sensorhub/ready`; iio-sensor-proxy HasAccelerometer=true. Enable: `sudo rc-update add t2s-sensorhub default` (done).
Guard: a failed start writes /var/lib/t2s-sensorhub/disabled; review the evidence, move `disabled` and `failed-*` into a `reviewed-<date>` dir, start again.
Never rmmod the sensor modules. Ambient light: restored in 05. Suspend with the hub: NOT tested.

## Cold boot (2026-11-16 14:42, verified)
Everything came up by itself after a reboot. Timeline: sensor modules+lhd at ~uptime 70-95 s ("Ready: live accelerometer and tablet mode available" ~94 s after boot, `ready` marker, iio-sensor-proxy restarted by the supervisor), only THEN GNOME shows the rotation toggle (PanelOrientationManaged=true). So autorotate is unavailable for the first ~1.5 min after boot; iio-sensor-proxy shows [failed] in rc-status until the supervisor restarts it. Cosmetic: could start the sensor stack earlier (before GDM) to shorten this.
