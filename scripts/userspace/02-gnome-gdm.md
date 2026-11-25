# Userspace step 2: GNOME Mobile + GDM + GPU (2026-11-16, verified)

Series: [01 device](01-device-package.md) | [02 GNOME/GDM](02-gnome-gdm.md) ([.sh](02-gnome-gdm.sh), [03 fixes](03-gnome-fixes.sh)) | [04 sensors](04-sensors.md) | [05 light/Flatpak](05-light-flatpak.md) | [06 audio](06-audio-silent.md) | [07 quick settings](07-quick-settings.md). Automated, with all fixes: [install-bundle](../../install-bundle/README.md) (`install.sh phase2, phase3`).

1. On the phone (online): `sudo apk add postmarketos-ui-gnome-mobile '!postmarketos-ui-gnome-mobile-openrc' '!postmarketos-config-nftables-rdpserver'` (563 pkgs, ~1.5 GB, ~2 min). Then `sudo rc-update del usb-signaller default` (it comes back and kills USB networking!).
2. Laptop: `scripts/userspace/02-gnome-gdm.sh` (copies GDM/session files + schema override; nothing enabled). Test by hand: `sudo rc-service t2s-drm start; sudo rc-service t2s-gpu start; sudo rc-service t2s-dm start` -> GDM greeter on the panel, log in.
3. Persist: `sudo rc-update add t2s-dm default; sudo rc-update add t2s-drm default; sudo rc-update add t2s-gpu default` (the script's --persist flag did NOT work through sudo-rs: run these directly).
4. Mesa 26.3 changed the Panfrost model table (72-byte entries): `pmaports/current/device-samsung-t2s/t2s-mesa-g78.py` now handles both layouts (old copy: archive/t2s-mesa-g78.py.before-mesa263). Push to /usr/libexec/t2s-mesa-g78 and run it; restart GDM. Verified: `eglinfo -B` -> "Mali-G57 MC14 (Panfrost)" (G78 relabelled), gnome-shell has no libLLVM.
5. `sudo apk add mesa-demos` for eglinfo/es2_info (run with the session env from /proc/<xdg-desktop-portal-gnome>/environ).
(At this point not yet restored; ALL DONE later the same day: overlays + cursor rule (03-gnome-fixes.sh), polkit user fix (phone-files/, bundle phase4), Flatpak icon sync (05), GTK4 touch patch (below), sensors (04), audio (06).)

## Fixes found after first login (2026-11-16 ~14:35)
- Missing icons AND wallpaper = glycin (image loaders, SVG/PNG) runs inside bubblewrap; stock Alpine bubblewrap fails on the 5.4 kernel ("Can't open source /: Function not implemented", no openat2/mount_setattr). Fix: install our fork: `pmaports/current/bubblewrap` -> `~/.local/var/pmbootstrap/packages/edge/aarch64/bubblewrap-0.13.1-r100.apk` (`sudo apk add --allow-untrusted`), pkgrel 100 so repo updates don't replace it. Test: `bwrap --unshare-all --ro-bind / / true` must exit 0. Then restart GDM.
- scripts/userspace/03-gnome-fixes.sh restores overlays (OSK, logout, PIN) + stuck-cursor udev rule: user confirmed cursor gone, keyboard works.
- /tmp on the phone is tmpfs: `mkdir -p /tmp/pkgs` again after every reboot before pushing apks.
- GTK4 touch fix: `patches/gtk4-r1/gtk4.0-4.24.1-r1.apk` + `gtk4.0-lang-4.24.1-r1.apk` (label touch no-select) installed over the repo r0: `sudo apk add --allow-untrusted /tmp/pkgs/gtk4.0-4.24.1-r1.apk /tmp/pkgs/gtk4.0-lang-4.24.1-r1.apk`. Takes effect for newly started GTK4 apps.
