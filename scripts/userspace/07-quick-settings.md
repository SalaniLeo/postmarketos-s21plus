# Userspace step 7: Quick Settings toggles (auto brightness, battery protection, flashlight) (2026-11-16, user confirmed)

Series: [01 device](01-device-package.md) | [02 GNOME/GDM](02-gnome-gdm.md) ([.sh](02-gnome-gdm.sh), [03 fixes](03-gnome-fixes.sh)) | [04 sensors](04-sensors.md) | [05 light/Flatpak](05-light-flatpak.md) | [06 audio](06-audio-silent.md) | [07 quick settings](07-quick-settings.md). Automated, with all fixes: [install-bundle](../../install-bundle/README.md) (`install.sh quick-settings`).

1. `features/autobrightness-toggle/deploy.sh` (laptop): extensions `t2s-autobrightness@local` (new; writes ambient-enabled on
   click and mirrors it into `checked`) and `t2s-batlimit@local` (fixed: writes one byte, an empty Uint8Array in
   replace_contents failed silently), CLI `/usr/local/bin/t2s-batlimit`; both added to org.gnome.shell enabled-extensions.
   Root service t2s-batlimit is in device-samsung-t2s (default runlevel): flag /var/lib/t2s-batlimit/enabled ->
   batt_full_capacity 80 / 0. Verified: on = 80 / "Not charging", off = 0 / "Full".
2. `features/torch-flash/deploy-fresh.sh` (laptop): /usr/lib/t2s-torch/t2s_torch.ko (vermagic 5.4.302-ProtonPlus-v6.1.0),
   guarded service t2s-torch (`rc-update add t2s-torch default`, guard /var/lib/t2s-torch, `ready` marker, LED off at
   start), /usr/local/bin/t2s-torch (20/40/60 mA, auto-off 600 s), app entry, extension `t2s-flashlight@local`.
3. Extensions load only at GNOME Shell start: `sudo rc-service t2s-dm restart`, log in again. User confirmed all three.
gsettings/gdbus over ssh: take XDG_RUNTIME_DIR, DBUS_SESSION_BUS_ADDRESS, WAYLAND_DISPLAY from
/proc/<pid of xdg-desktop-portal-gnome>/environ, and re-read them after every GDM restart (the bus address changes).
