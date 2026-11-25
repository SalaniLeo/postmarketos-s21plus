# Userspace step 5: ambient light proxy + Flatpak (2026-11-16)

Series: [01 device](01-device-package.md) | [02 GNOME/GDM](02-gnome-gdm.md) ([.sh](02-gnome-gdm.sh), [03 fixes](03-gnome-fixes.sh)) | [04 sensors](04-sensors.md) | [05 light/Flatpak](05-light-flatpak.md) | [06 audio](06-audio-silent.md) | [07 quick settings](07-quick-settings.md). Automated, with all fixes: [install-bundle](../../install-bundle/README.md) (`install.sh phase6`).
- Flatpak: `sudo apk add flatpak` (needs bubblewrap r100, see 02). Icon sync: `scripts/gnome-mobile/gnome-config/t2s-flatpak-icon-sync` -> /usr/local/bin (755) + `t2s-flatpak-icon-sync.desktop` -> /etc/xdg/autostart (script fixed to mkdir ~/.local/share/icons). No Flatpak remote/apps added (user's choice).
- Ambient light: custom iio-sensor-proxy (features/sensorhub/light-proxy/README.md). Built ON the phone: `apk add --virtual .t2s-build meson samurai gcc musl-dev linux-headers glib-dev libgudev-dev polkit-dev patch`; source iio-sensor-proxy-3.9 (sha256 af5edd30...49ae4 verified), copy drv-ssp-light.c to src/, `patch -p1 < ssp-light-integration.patch`, meson (args in that README), `samu -C build src/iio-sensor-proxy`; install ONLY the binary to /usr/local/libexec/iio-sensor-proxy-t2s; `sed` the `command=` line of /etc/init.d/iio-sensor-proxy (backup .before-t2s-light); `apk del .t2s-build`; restart the service. A proxy package update may overwrite the init script: recheck.
- GNOME: `gsettings set org.gnome.settings-daemon.plugins.power ambient-enabled true` (per-user, as the user had it).
- Update 15:12: rebuilt with the `T2S_LIGHT_SCALE` brightness bias (drv-ssp-light.c); prebuilt binary in
  `features/sensorhub/light-proxy/bin/iio-sensor-proxy-t2s` (sha256 5c74f0f7...1741e), old one kept on the phone as
  `.before-scale`. `/etc/conf.d/iio-sensor-proxy`: `export T2S_LIGHT_SCALE=1.5` (1.2 dimmer, 2.0 brighter; edit +
  `sudo rc-service iio-sensor-proxy restart`). Verified lux 29 -> 43.5, backlight 39 -> 63. The bundle installs the
  prebuilt binary; the on-phone build above is only its fallback.

# Device package rebuilt: device-samsung-t2s-16-r1 (2026-11-16)
Why: the packaged `t2s-mesa-g78` (and its apk trigger after any /usr/lib change) did not know Mesa 26.3's Panfrost table, so a package upgrade would silently drop GNOME back to llvmpipe. r1 ships the fixed script (pmaports/current/device-samsung-t2s/t2s-mesa-g78.py, both layouts). Built from pmbootstrap's cache recipe (device/testing/device-samsung-t2s; pkgrel 0->1), saved in `packages-built/`; originals before the change: archive/device-16-r0-cache/. Installed on the phone; verified afterwards: sshd, no dropbear, no usb-signaller, T2S_AUDIO=no, Mesa patched.
Note: pmaports/current/* copies carry a bogus "no longer up to date" header on some files; build from the pmbootstrap cache dir.
