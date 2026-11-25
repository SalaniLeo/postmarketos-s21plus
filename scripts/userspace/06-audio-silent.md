# Userspace step 6: audio, brought up SILENT (2026-11-16, user away: no playback tests)

Series: [01 device](01-device-package.md) | [02 GNOME/GDM](02-gnome-gdm.md) ([.sh](02-gnome-gdm.sh), [03 fixes](03-gnome-fixes.sh)) | [04 sensors](04-sensors.md) | [05 light/Flatpak](05-light-flatpak.md) | [06 audio](06-audio-silent.md) | [07 quick settings](07-quick-settings.md). Automated, with all fixes: [install-bundle](../../install-bundle/README.md) (`install.sh phase7`).
1. Firmware: `pmbootstrap build firmware-samsung-t2s` (aport v3, blobs from github Exynos-2100/android_vendor_samsung_t2s @680ac78b, sha512 pinned; approved by the user) -> `packages-built/firmware-samsung-t2s-3-r0.apk`; `sudo apk add --allow-untrusted` (39 files in /lib/firmware: calliope_*, cs35l40-*, abox_tplg, vts...).
2. Silence BEFORE bring-up: `gsettings set org.gnome.desktop.sound event-sounds false` and `input-feedback-sounds false` (user session); `/etc/dconf/db/gdm.d/00-t2s` gets `[org/gnome/desktop/sound] event-sounds=false` + `dconf update` (login screen).
3. Bring-up: `T2S_AUDIO=yes` in /etc/conf.d/t2s-audio; service t2s-audio (default runlevel) runs /usr/libexec/t2s-audio (guarded: `inprogress` marker, disables itself if a run does not survive 300 s). Result: cards UnboundPrince/aboxvdma/aboxdump, `t2s-audio: calliope: OWI0`, survived 300 s.
4. PulseAudio sink `alsa_output.platform-sound.HiFi__Speaker__sink` renamed "Speakers" via `update-sink-proplist ... device.description="Speakers"` in /etc/pulse/default.pa.d/50-t2s-audio.pa. Sink set muted + volume 0% (`pactl set-sink-mute <sink> 1; pactl set-sink-volume <sink> 0%`), survives a pulseaudio restart.
TO USE AUDIO AGAIN (when home): `pactl set-sink-mute @DEFAULT_SINK@ 0; pactl set-sink-volume @DEFAULT_SINK@ 40%` (old safe raw volume ~690 of 817 max, never exceed 817), `gsettings set org.gnome.desktop.sound event-sounds true` if wanted.
NOT done: no sound was ever played in this session.
Update 15:09: UCM `Comment "Speakers"` in /usr/share/alsa/ucm2/Samsung/t2s/HiFi.conf on the phone; repo copies updated
(pmaports/current/device-samsung-t2s/ucm-t2s-HiFi.conf and the pmbootstrap cache recipe). Both this file and
/etc/pulse/default.pa.d/50-t2s-audio.pa belong to device 16-r1: a device package upgrade restores the packaged copies
(re-run bundle phase7) until they are packaged in device 17.
