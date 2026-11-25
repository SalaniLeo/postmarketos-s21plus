# Samsung SSP ambient light for GNOME

## Current preference (2026-11-18)

The hub and custom proxy were restored; `HasAmbientLight=true`. The user requested
keeping automatic brightness **off** (`ambient-enabled=false`). Physical lighting
response was not retested in this recovery. See the parent README for the startup fix.

## Current state (2026-11-16 reinstall) - read this first

- Prebuilt binary with brightness bias support: `bin/iio-sensor-proxy-t2s`
  (sha256 `5c74f0f7c618ec14c5198876bdcfde5dbca13177035939302a49b552acff8c2d`), built on the phone from
  iio-sensor-proxy 3.9 + this `drv-ssp-light.c` + `ssp-light-integration.patch` (recipe below, unchanged).
  Installed as `/usr/local/libexec/iio-sensor-proxy-t2s` (previous build kept on the phone as
  `iio-sensor-proxy-t2s.before-scale`). install-bundle phase6 installs this binary directly; the on-phone
  build is only a fallback.
- **T2S_LIGHT_SCALE**: optional env bias read by `drv-ssp-light.c`; it multiplies the reported lux so GNOME's
  adaptive brightness curve lands brighter or dimmer. Set in `/etc/conf.d/iio-sensor-proxy`:
  `export T2S_LIGHT_SCALE=1.5` (installed value). Tunable: 1.2 dimmer, 2.0 brighter, 1.0 = raw lux. After an edit:
  `sudo rc-service iio-sensor-proxy restart`. Verified 2026-11-16: lux 29 -> 43.5, backlight 39 -> 63.
- Init script: only the `command=` line of `/etc/init.d/iio-sensor-proxy` points to the custom binary (backup
  `/etc/init.d/iio-sensor-proxy.before-t2s-light`). A package update may overwrite it: recheck.
- GNOME: `org.gnome.settings-daemon.plugins.power ambient-enabled true` (per user).
- Needs the sensor hub service (../README.md) running; light appears together with autorotate ~1.5 min after boot.
- The build toolchain is temporary: `apk add --virtual .t2s-build meson samurai gcc musl-dev linux-headers
  glib-dev libgudev-dev polkit-dev patch`, removed afterwards with `apk del .t2s-build`.

The sections below describe the first implementation (2026-11-15); the installed SHA256 quoted there is the
old binary.

Implemented and user-confirmed on 2026-11-15. The existing sensor hub and
TMD4912 light sensor work; upstream iio-sensor-proxy 3.9 does not understand
the Samsung opaque IIO record. This adds a narrowly matched light driver
without changing the kernel, EFS/calibration storage, or security policies.

## Source and build

Upstream: https://gitlab.freedesktop.org/hadess/iio-sensor-proxy/-/archive/3.9/iio-sensor-proxy-3.9.tar.gz

Archive SHA256:
`af5edd307dcfa52dc3a242d13b7cc756e90a71640caf332efbad960e21649ae4`

Copy drv-ssp-light.c into upstream src/, then apply
ssp-light-integration.patch. Native build directory on the phone:
/home/user/build/t2s-light-proxy/iio-sensor-proxy-3.9.

Build dependencies added: meson, samurai, libgudev-dev, polkit-dev (and their
normal dependencies). No policy files were modified. Meson arguments:

```sh
NINJA=samu meson setup build --prefix=/usr -Dssc-support=disabled \
  -Dgtk-tests=false -Dtests=false \
  -Dsystemdsystemunitdir=/usr/lib/systemd/system \
  -Dudevrulesdir=/usr/lib/udev/rules.d
samu -C build src/iio-sensor-proxy src/test-orientation src/test-mount-matrix
```

Only the executable was deployed. Do not run meson install: the generated
D-Bus/polkit/udev files are deliberately not part of this deployment.

## Adapter behavior

- Matches IIO name light_sensor and the exact
  scan_elements/in_timestamp_type `le:s152/152X2>>0`.
- Reads 38-byte records: 30-byte packed light payload plus 8-byte timestamp.
  The first little-endian u32 is the hub-computed lux value. Carries partial
  records across reads and publishes the latest full sample in lux.
- Enables LIGHT_SENSOR bit9 only while claimed; preserves accelerometer
  bit0 and other sensor bits. Releases bit9 only if this proxy enabled it.
- Polls at 400ms with hub sampling requested at 500ms. Uses one write syscall
  for sysfs: Samsung's set_sensor_delay returns zero even on success, which
  causes buffered Python file writes to spin retrying. The initial diagnostic
  hit that condition and was terminated; the adapter avoids it.
- Reports HasAmbientLight and LightLevel through the existing SensorProxy
  D-Bus API; GNOME's native sensor daemon performs brightness adjustment.

## Deployment and validation

Installed binary: /usr/local/libexec/iio-sensor-proxy-t2s.
SHA256 (2026-11-15 build, superseded by the scale build above): `0711181958284a59b713e026972d7e9ddef2af766d5665fe4474eb605545f204`.

Changed only the command path in /etc/init.d/iio-sensor-proxy. Original
init script backup: /etc/init.d/iio-sensor-proxy.before-t2s-light.
Packaged /usr/libexec/iio-sensor-proxy remains unchanged. A package update
may overwrite the init script; recheck the command path afterward.

- Five existing orientation/mount-matrix regression checks passed.
- Temporary candidate tested live before persistent installation.
- Physical lighting changes produced changing real lux, including
  0,1,4,15,43,135. GNOME logs show corresponding native backlight transitions.
- User confirmed brightness responds to covering/uncovering the sensor.
- ambient-enabled set true; installed proxy supervised and running.
- HasAccelerometer=true, HasAmbientLight=true, light bit+accel bit=513.
  GNOME PanelOrientationManaged=true. The user's current rotation-lock
  preference was left intact.
- At user request, raised perceived brightness preference from ~0.307 to
  0.39 using SensorDaemon.SetBacklightManually. This adjusts the native
  adaptive-brightness offset, not the ambient-enabled switch. Automatic
  output continues to move with lighting. Manual offset is session state.
- No reboot performed; cold-boot/suspend behavior remains unverified.

## Rollback

Stop iio-sensor-proxy, restore its backed-up init script, and start it again.
Set org.gnome.settings-daemon.plugins.power ambient-enabled to false if
manual brightness is desired. Keep the sensor-hub service and accel/tablet
helpers for rotation. Archive the custom binary if removal is wanted.

## Post-reboot recovery (2026-11-15)

A sensor-hub firmware startup timeout left its persistent startup guard disabled,
so the proxy had no sensor devices. Restoring the tested hub stack and its OpenRC
supervisor restored the custom proxy. The owner confirmed adaptive brightness
responds again. See the parent README for evidence and the remaining cold-boot
verification requirement.
