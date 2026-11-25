# autobrightness-toggle: Quick Settings "Auto Brightness" toggle

Status: **DEPLOYED / WORKING** (2026-11-16, user confirmed after a GDM restart and re-login). Part of
[`../../install-bundle/`](../../install-bundle/README.md) phase `quick-settings`.

## What
GNOME Shell 48 extension `t2s-autobrightness@local` (`gnome-extension/`): a Quick Settings toggle for
`org.gnome.settings-daemon.plugins.power ambient-enabled`, i.e. GNOME's adaptive brightness driven by the
ambient light sensor (needs the sensor hub and the custom light proxy: `../sensorhub/light-proxy/README.md`).
Subtitle "Follows ambient light" when on.

## Implementation notes
- This Shell does not flip `checked` on a tap by itself: the toggle writes the setting on `clicked` and mirrors the
  setting back into `checked` on `changed::ambient-enabled`. Do not rely on a property bind.
- Do not name a method `_subtitle`: it clashes with QuickToggle's own member.

## Deploy
`deploy.sh` (laptop) installs this extension together with `t2s-batlimit@local` and the `t2s-batlimit` CLI
(`../battery-limit/`) into `~/.local/share/gnome-shell/extensions` and adds both to `org.gnome.shell
enabled-extensions` (needs the session env in /tmp/sess.env, taken from
`/proc/<pid of xdg-desktop-portal-gnome>/environ`: XDG_RUNTIME_DIR, DBUS_SESSION_BUS_ADDRESS, WAYLAND_DISPLAY;
re-read after every GDM restart). Extensions load only at the next GNOME Shell start: `sudo rc-service t2s-dm
restart` and log in again. The install bundle does the same idempotently.

## Rollback
Remove `~/.local/share/gnome-shell/extensions/t2s-autobrightness@local` and its entry in enabled-extensions;
restart t2s-dm. The setting itself stays as it was.
