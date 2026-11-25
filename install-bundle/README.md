# samsung-t2s install bundle (Galaxy S21+ SM-G996B, postmarketOS, kernel r22)

Built 2026-11-16 from the repo state verified on the phone that day. Installs, from a freshly
flashed bare rootfs, exactly the setup that was running then: GNOME Mobile 48 via GDM (t2s-dm),
Panfrost GPU acceleration, GNOME touch fixes (OSK hide, logout, PIN keypad, OSK per tap), stuck-cursor
rule, icons + wallpaper fix (patched bubblewrap), GTK4 label touch fix, polkit fix, sensor hub +
autorotate, ambient light + auto-brightness (with T2S_LIGHT_SCALE bias), Flatpak + icon sync, and
audio brought up SILENT (sink "Speakers" muted at 0%), the front camera as a PipeWire source ("Front camera",
HAL-free, auto exposure + autofocus), Quick Settings toggles for Auto brightness,
Battery protection (80% limit) and Flashlight. Device package 16-r1, firmware 3-r0.

Source docs for every step: `../scripts/userspace/01..06`, `../features/sensorhub/README.md`,
`../features/sensorhub/light-proxy/README.md`, `../features/{autobrightness-toggle,battery-limit,torch-flash}/`,
kernel history `../kernels/HANDOFF.md`.

## Rules the scripts follow
- Never flash, never reboot, never play audio, never switch the torch on, never touch EFS/SEC_EFS/CPEFS/BOOTLOADER/PARAM/UP_PARAM/RADIO.
- Never store passwords or keys: you type the phone password (ssh-copy-id, sudo setup) and the Wi-Fi
  password (`nmcli --ask`) yourself.
- Phases are idempotent: re-running one is safe. `--dry-run` only prints the commands.
- The phone needs internet (Wi-Fi) for phase1/2/6: apk pulls packages from the postmarketOS/Alpine repos.

## Order of operations
| step | who | command |
|---|---|---|
| 0 | you | `./install.sh phase0` prints this list with full paths |
| 1 | you | flash: `heimdall flash --BOOT flash/boot.img --VENDOR_BOOT flash/vendor_boot.img` and `heimdall flash --USERDATA ../images/rootfs-sparse.img` |
| 2 | you | `ssh-keygen -R 172.16.42.1`; `ssh-copy-id -o StrictHostKeyChecking=accept-new -o IdentitiesOnly=yes user@172.16.42.1` |
| 3 | you | `ssh -t user@172.16.42.1 'echo "user ALL=(ALL) NOPASSWD: ALL" \| sudo tee /etc/sudoers.d/t2s-nopasswd && sudo chmod 440 /etc/sudoers.d/t2s-nopasswd && sync'` |
| 4 | script | `./install.sh wifi` (Wi-Fi firmware + r22 modules staged in /tmp/m, `modprobe -d /tmp/m -S 5.4.302-ProtonPlus-v6.1.0 dhd_bcm4375`) |
| 5 | you | `ssh -t user@172.16.42.1 'sudo nmcli device wifi connect "<ssid>" --ask'` |
| 6 | script | `./install.sh phase1` |
| 7 | you | `ssh user@172.16.42.1 'sync; sudo reboot'`; reconnect Wi-Fi (step 5) if it did not come back |
| 8 | script | `./install.sh phase2 phase3 quick-settings phase4 phase5 phase6 phase7 camera phase8` (or `./install.sh all`) |
| 9 | you | log in on the phone when GDM appears (phase2), and again after phase3 and after quick-settings: both restart the login screen (GNOME Shell only loads overlays/extensions at start). quick-settings and phase7 wait for the login |
| 10 | you | optional cold-boot check: `ssh user@172.16.42.1 'sync; sudo reboot'`, wait ~2 min, `./install.sh phase8` |

`./install.sh all` = phase1, phase2, phase3, quick-settings, phase4..phase7, camera, phase8; after phase1 it stops and asks for the reboot; run it again after the
reboot (phase1 is then a no-op). Host override: `T2S_HOST=user@<ip> ./install.sh ...`.

## Phases
| phase | does | source doc |
|---|---|---|
| phase0 | prints the manual steps (flash, access, Wi-Fi) | kernels/README.md |
| wifi | bare rootfs only: Wi-Fi firmware to /lib/firmware, modules to /tmp/m (never /lib/modules), load dhd_bcm4375 | kernels/r19/README.md |
| phase1 | `apk add --allow-untrusted` device-samsung-t2s-16-r1, nonfree-firmware-16-r1, firmware-samsung-t2s-3-r0, linux-samsung-p3s r22; dropbear out / sshd in; usb-signaller out; T2S_AUDIO=no | 01-device-package.md |
| phase2 | `apk add postmarketos-ui-gnome-mobile '!postmarketos-ui-gnome-mobile-openrc' '!postmarketos-config-nftables-rdpserver' mesa-demos`; bubblewrap r100; gtk4.0 r1 + lang; GDM/session files, dconf, schema override, hidden stock sessions, AccountsService; runs t2s-mesa-g78; enables + starts t2s-drm t2s-gpu t2s-dm | 02-gnome-gdm.md/.sh |
| phase3 | shell overlays in /usr/local/share/gnome-t2s/overlay (keyboard.js, main.js, unlockDialog.js, authPrompt.js, inputMethod.js), session wrapper, udev rule 90-t2s-ignore-touchpad; restarts t2s-dm | 03-gnome-fixes.sh |
| quick-settings | extensions t2s-autobrightness@local (writes ambient-enabled on click, mirrors it back), t2s-batlimit@local, t2s-flashlight@local into ~/.local/share/gnome-shell/extensions + enabled-extensions; CLI /usr/local/bin/t2s-batlimit (service t2s-batlimit from the device package: flag /var/lib/t2s-batlimit/enabled -> batt_full_capacity 80/0); torch: /usr/lib/t2s-torch/t2s_torch.ko, guarded service t2s-torch (enabled, starts with the LED off), /usr/local/bin/t2s-torch, app entry; restarts t2s-dm | features/autobrightness-toggle, battery-limit, torch-flash |
| phase4 | polkit: D-Bus service override (polkitd started as user polkitd) + /etc/conf.d/polkit command_user; replaces a root polkitd; no rule/policy edits | phone-files/ |
| phase5 | sensor hub: modules + prebuilt helpers to /usr/lib/t2s-sensorhub, /opt/t2s-android (bionic root + data dirs), service; start, wait for `ready` (up to 180 s), enable | 04-sensors.md |
| phase6 | `apk add flatpak`, icon sync + autostart; light proxy binary to /usr/local/libexec/iio-sensor-proxy-t2s (fallback: on-phone build), init script command path (backup .before-t2s-light), /etc/conf.d/iio-sensor-proxy `export T2S_LIGHT_SCALE=1.5`, ambient-enabled true | 05-light-flatpak.md |
| phase7 | event sounds off (user + GDM), HiFi.conf with `Comment "Speakers"`, 50-t2s-audio.pa with the "Speakers" rename, T2S_AUDIO=yes, guarded bring-up via t2s-audio, every sink muted + 0% | 06-audio-silent.md |
| camera | front camera: 8 camera modules (r16 fimc-is + sensors + AK737x actuator, t2s_mcd_shim, t2s_csis_clr) and prebuilt iscap + t2s-camd to /usr/lib/t2s-camera (never /lib/modules), camera firmware to /lib/firmware (manifest /var/lib/t2s-features/camera-fw.files), /etc/udev/rules.d/60-persistent-v4l.rules (exynos-is skip) + 99-t2s-exynos-is-lock.rules, /etc/wireplumber/wireplumber.conf.d/51-t2s-hide-raw-camera-nodes.conf, guarded services t2s-camera (late module load, bootloop marker) + t2s-camd (root, publishes "Front camera" into the user PipeWire) | features/camera-front |
| phase8 | PASS/FAIL table: packages, services, GPU, Wi-Fi/BT, sensors, light, polkit, audio muted, extensions ACTIVE, camera services + ready + "Front camera" source, torch LED 0, t2s-batlimit on/off round trip (restores the previous setting) | - |

## File tree (164 MB, tarball ~150 MB)
```
install.sh                         8 KB   laptop driver
phone/lib.sh wifi.sh phase1-8.sh quick-settings.sh  44 KB   run on the phone as root (pushed to /tmp/t2s-bundle)
flash/boot.img                    24.1 MB r22 kernel (sha256 5c673166...3afb)
flash/vendor_boot.img             13.0 MB r22 + r18 DTB (sha256 7449f553...4c44)
pkgs/linux-samsung-p3s-5.4.302-r22.apk     19.1 MB
pkgs/device-samsung-t2s-16-r1.apk          96 KB  (+ nonfree-firmware-16-r1, 4 KB)
pkgs/firmware-samsung-t2s-3-r0.apk         6.1 MB (Wi-Fi, BT, audio DSP/amp blobs)
pkgs/gnome/bubblewrap-0.13.1-r100.apk      32 KB
pkgs/gnome/gtk4.0-4.24.1-r1.apk            9.5 MB (+ gtk4.0-lang-4.24.1-r1, 5.7 MB)
files/wifi/                        1.3 MB  bcmdhd_sta.bin_b1, bcmdhd_clm.blob, 2 nvram (same as in firmware 3-r0)
files/gdm/                         32 KB   custom.conf, dconf profile, 00-t2s (incl. event-sounds=false), t2s-dm init + guard
files/gnome/                       240 KB  overlays, gnome-t2s-gdm-session, schema override, udev rule
files/polkit/                      8 KB
files/sensorhub/                   11.4 MB sensors_core.ko, broadcom-sensorhub.ko, t2s-accel-bridge, t2s-tablet-mode, run.py, lhd launcher, init/conf
files/sensorhub/android/           6.2 MB  GSI rp1a bionic libs + linker64, lhd (closed Broadcom daemon), lhd.conf
files/light-proxy/                 400 KB  iio-sensor-proxy-t2s with scale support (sha256 5c74f0f7...1741e), conf.d, src/ (fallback build)
files/audio/                       8 KB    HiFi.conf (UCM, Comment "Speakers"), 50-t2s-audio.pa
files/flatpak/                     8 KB
files/camera/                      10 MB   8 camera .ko, iscap, t2s-camd (aarch64 musl, stripped), init/conf, udev + WirePlumber rules
files/camera/firmware/             57 MB   is_lib, is_rta, is_mcu_fw, setfile_{2ld,3j1,gw2,imx563} (Exynos-2100/android_vendor_samsung_p3s @469905d3)
files/quick-settings/              204 KB  3 extensions, t2s-batlimit + t2s-torch CLIs, t2s-torch.initd + .desktop, t2s_torch.ko (vermagic 5.4.302-ProtonPlus-v6.1.0)
SHA256SUMS                                 every file above
```
Not included: `images/rootfs-sparse.img` (696 MB, sha256
`ac4eca2f8aca163c1d3506b72f130dc7628b4fc2085e79ef6a2d24308a667ea4`, in the repo's `images/`), the 598 MB
GSI zip (the needed libs are already extracted in files/sensorhub/android), build trees.

## Pitfalls learned (all hit during the 2026-11-16 reinstall)
- **usb-signaller** (postmarketos-usb-moded) comes back after apk installs and kills USB networking:
  every phase that runs apk removes it from the default runlevel again.
- **postmarketos-base-downstream-dropbear** swaps OpenSSH for dropbear: phase1 re-enables sshd, removes dropbear.
- **/tmp on the phone is tmpfs**, wiped at reboot: the script re-pushes /tmp/pkgs and /tmp/t2s-bundle every run
  (by hand: `mkdir -p /tmp/pkgs` again).
- **sync** before every reboot or flash. Unsynced writes lost the ssh key + sudo once; two forced reboots
  in a row left the loop rootfs needing repair (bootloop).
- **Never put test modules in /lib/modules** before the device package is installed: udev autoloads the
  display stack out of order -> bootloop. On the bare rootfs use /tmp/m with `modprobe -d /tmp/m -S ...`.
- **`sudo -E` with PERSIST=1 did not pass through sudo-rs**: services are enabled with direct `rc-update add`.
- The device package enables t2s-drm/t2s-gpu only if greetd exists: phase2 enables them itself.
- **Patched bubblewrap r100 is required**: stock bwrap fails on kernel 5.4 ("Can't open source /: Function
  not implemented"), glycin (image loaders) then fails and icons + wallpaper vanish. Test:
  `bwrap --unshare-all --ro-bind / / true`. pkgrel 100 keeps repo updates from replacing it.
- **Mesa 26.3 changed the Panfrost model table** (72-byte entries): t2s-mesa-g78 in device 16-r1 handles both
  layouts; with 16-r0 a Mesa upgrade silently fell back to llvmpipe. `GL_RENDERER` reads
  "Mali-G57 MC14 (Panfrost)" because the G78 is relabelled as that model entry; this is expected.
- **polkit root cause**: polkitd started as root drops privileges with setreuid() and becomes non-dumpable;
  on 5.4 /proc/self/fdinfo is then unreadable, every pidfd lookup fails ("Process not found"), so no
  authorization dialog works. Fix = start it as polkitd (phase4). The OpenRC `polkit` service may show
  [failed]: polkitd is D-Bus activated; harmless.
- **Sensor guard**: a failed start writes /var/lib/t2s-sensorhub/disabled and blocks later boots. Review
  /var/log/t2s-sensorhub.log and failed-*, then `mkdir reviewed-<date>; mv disabled failed-* reviewed-<date>/`
  in /var/lib/t2s-sensorhub and start again. Without /opt/t2s-android/data, lhd prints "already running" and
  the guard disables itself (phase5 creates the dirs).
- **Never rmmod the sensor modules**; stop the service and reboot instead.
- **Autorotate appears ~1.5 min after boot**: sensor modules + lhd ready ~94 s after boot, then the supervisor
  restarts iio-sensor-proxy and GNOME shows the rotation toggle. iio-sensor-proxy may show [failed] until then.
- **Light bias**: `T2S_LIGHT_SCALE` in /etc/conf.d/iio-sensor-proxy multiplies the reported lux (1.5 installed;
  1.2 dimmer, 2.0 brighter; 1.0 = raw). Edit, then `sudo rc-service iio-sensor-proxy restart`.
  A iio-sensor-proxy package update may overwrite /etc/init.d/iio-sensor-proxy: recheck its `command=` line.
- **Audio is silent by default**: sink muted at 0%, event sounds off. Unmute in the phone session:
  `pactl set-sink-mute @DEFAULT_SINK@ 0; pactl set-sink-volume @DEFAULT_SINK@ 40%`; optional
  `gsettings set org.gnome.desktop.sound event-sounds true`. Never exceed raw 817 (0 dB) on the amps.
  No sound was ever played on this install: speaker playback is untested.
- The audio bring-up has a freeze/deadlock risk and is guarded (inprogress marker; a run that does not
  survive 300 s sets T2S_AUDIO=no and leaves failed-* in /var/lib/t2s-audio). phase7 refuses to run over failed-*.
- HiFi.conf and 50-t2s-audio.pa are files of device-samsung-t2s 16-r1; a device package upgrade puts back the
  packaged copies (long UCM Comment, no "Speakers" rename). Re-run phase7 afterwards (it stays muted).
- Wi-Fi may not reconnect after the first reboot: run the nmcli line again.
- **GNOME Shell extensions load only at shell start**: quick-settings restarts t2s-dm (log in again).
- **gsettings/gdbus/gnome-extensions over ssh** need the session env (XDG_RUNTIME_DIR, DBUS_SESSION_BUS_ADDRESS,
  WAYLAND_DISPLAY) from `/proc/<pid of xdg-desktop-portal-gnome>/environ`; re-read it after every GDM restart
  (the bus address changes; a stale portal of the old session can survive). phone/lib.sh `user_env` does this.
- Auto brightness extension: writes ambient-enabled on click and mirrors the setting into `checked` (do not rely
  on a property bind); never name a method `_subtitle` in a QuickToggle subclass (clashes with GNOME's own).
- Battery protection extension: `replace_contents` with an empty Uint8Array fails silently; it writes one byte.
- Torch: 20/40/60 mA only, auto-off after 600 s, starts off. Guard: an interrupted start writes
  /var/lib/t2s-torch/disabled (review failed-*, remove both, start again).
- Camera (phase `camera`): front camera only, HAL-free (no ISP: software debayer, AE, contrast AF, hot-pixel
  correction, chroma denoise). The r22 kernel still builds no camera modules (r16 put them in the ramdisk and
  the phone stopped booting: ramdisk > 15 MiB); the r16 modules load late from /usr/lib/t2s-camera instead.
  Guard: if a camera load ever crashes the phone, the next boot writes /var/lib/t2s-camera/disabled and skips
  the camera (review failed-*, rm disabled). Rear wide / ultrawide need the ISP path (not done); rear tele works
  but is not in the default set (T2S_CAMS=front,tele in /etc/conf.d/t2s-camd + rails, see features/camera-front).

## Rollback
- Whole install: re-flash `images/rootfs-sparse.img` to USERDATA (wipes everything; redo access).
- Kernel: re-flash an older pair, e.g. `../kernels/r21/images` (kernel-only flash keeps the rootfs).
- phase7: `sudo sed -i 's/^T2S_AUDIO=.*/T2S_AUDIO=no/' /etc/conf.d/t2s-audio` and reboot.
- camera: `sudo rc-update del t2s-camd default; sudo rc-update del t2s-camera default; sudo sed -i 's/^T2S_CAMERA=.*/T2S_CAMERA=no/' /etc/conf.d/t2s-camera` and reboot (the modules cannot be unloaded). Full removal: features/camera-front/rollback.sh.
- phase6 light: `sudo cp -p /etc/init.d/iio-sensor-proxy.before-t2s-light /etc/init.d/iio-sensor-proxy;
  sudo rm /etc/conf.d/iio-sensor-proxy; sudo rc-service iio-sensor-proxy restart`; ambient-enabled false.
- quick-settings: `t2s-batlimit off`; `sudo rc-update del t2s-torch default`; remove the three
  `~/.local/share/gnome-shell/extensions/t2s-*@local` dirs and their entries in org.gnome.shell enabled-extensions.
- phase5: `sudo rc-update del t2s-sensorhub default`, T2S_SENSORHUB=no, reboot (no rmmod).
- phase4: `sudo rm /usr/local/share/dbus-1/system-services/org.freedesktop.PolicyKit1.service /etc/conf.d/polkit`, reboot.
- phase3: `sudo rm -r /usr/local/share/gnome-t2s /etc/udev/rules.d/90-t2s-ignore-touchpad.rules`, restart t2s-dm.
- phase2: `sudo rc-update del t2s-dm default; sudo rc-update del t2s-drm default; sudo rc-update del t2s-gpu default`
  -> console only after reboot; hidden sessions are in /var/lib/t2s-dm-guard/orig-sessions.

## Not included / not working
Camera (all sensors), modem/calls/SMS/mobile data, GPS/GNSS, NFC, Vulkan, fingerprint; suspend with the
sensor hub untested; sustained GPU load untested; speaker playback untested (audio only brought up silent).
Other features under ../features/ (haptics, display colour, MTP, OOM guard, ...) are not part of this bundle;
see ../features/INDEX.md.
