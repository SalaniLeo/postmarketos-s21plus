# features/ index

Working feature deployments only. Last reviewed **2026-11-16** (reinstall on kernel r22). All of them are part of
[`../install-bundle/`](../install-bundle/README.md); for the overall device state see [`../PHONE-RECAP.md`](../PHONE-RECAP.md).

Deploy scripts run from the laptop (`ssh user@172.16.42.1`, passwordless sudo on the phone). Common helper:
`_lib/t2s-deploy.sh` (push with one-time backup, manifest in `/var/lib/t2s-features/<feature>.files`, used by the
`rollback.sh` scripts).

| feature | status | what | deploy | bundle phase |
|---|---|---|---|---|
| [sensorhub](sensorhub/README.md) | Startup repaired 2026-11-18; live data verified; rotation locked by preference; cold boot of fix unverified | Broadcom sensor hub modules, lhd, accelerometer bridge, tablet-mode signal, guarded service | `sensorhub/deploy-fresh.sh`, then start + enable the service | phase5 |
| [sensorhub/light-proxy](sensorhub/light-proxy/README.md) | Sensor detected after recovery; automatic brightness off by preference; light response not retested | custom iio-sensor-proxy with the Samsung light driver; `T2S_LIGHT_SCALE=1.5` | prebuilt `bin/iio-sensor-proxy-t2s` (build recipe in README) | phase6 |
| [autobrightness-toggle](autobrightness-toggle/README.md) | WORKING (user confirmed) | Quick Settings toggle for ambient-enabled | `autobrightness-toggle/deploy.sh` (also installs battery-limit's extension + CLI) | quick-settings |
| [battery-limit](battery-limit/README.md) | WORKING (CLI verified, UI user confirmed) | 80% charge limit: CLI + Quick Settings toggle over the packaged t2s-batlimit service | `autobrightness-toggle/deploy.sh` (or `battery-limit/deploy.sh`) | quick-settings |
| [torch-flash](torch-flash/README.md) | WORKING (user confirmed) | rear LED flashlight: LED adapter module, guarded t2s-torch service, CLI, app entry, Quick Settings toggle | `torch-flash/deploy-fresh.sh` | quick-settings |
| [camera-front](camera-front/README.md) | WORKING (user: "flawless" on the live setup 2026-11-16; persistent install new) | front camera as PipeWire source "Front camera" (GNOME Camera): HAL-free capture, AE, AF, hot-pixel fix, chroma denoise; guarded late module load | `camera-front/deploy.sh` (= `install-bundle/install.sh camera`) | camera |
| [zram-writeback](zram-writeback/README.md) | WORKING (2026-11-25: 5.4 GB hog + Cyberpunk runs, no OOM) | zram writeback of cold pages + 5 GB swapfile on the old SUPER partition (9.2 GB swap) | format SUPER once (README), then `zram-writeback/deploy.sh` | not in bundle |

| [haptics-vibra](haptics-vibra/README.md) | WORKING (user confirmed via fbcli, 2026-11-16) | CS40L25A firmware + t2s-vibrad uinput shim so feedbackd can vibrate; first boot after firmware bootlooped twice (I2C hang in cs40l2x probe, see README) | `haptics-vibra/deploy.sh stage1`, reboot, `deploy.sh enable` | not in bundle |

| [osk-haptics](osk-haptics/README.md) | FIX DEPLOYED, re-test pending (2026-11-16: earlier versions looped; timeout -1 fix not yet confirmed by user) | GNOME Shell extension: one feedbackd `button-pressed` buzz per on-screen-keyboard key (hooks Gjs_ui_keyboard_Key 'pressed') | `osk-haptics/deploy.sh`, then re-login | not in bundle |
GNOME Shell extensions load only at the next GNOME Shell start (`sudo rc-service t2s-dm restart`, log in again).
gsettings/gdbus over ssh need XDG_RUNTIME_DIR, DBUS_SESSION_BUS_ADDRESS and WAYLAND_DISPLAY from
`/proc/<pid of xdg-desktop-portal-gnome>/environ`, re-read after every GDM restart.

## Not working / archived
Features that were never verified on the current install, blocked or only prepared (camera-main, display-color,
fingerprint, no-idle-suspend, oom-guard, ppd-bridge, t2s-status, usb-mtp, usb-otg-host, waydroid-*)
were moved on 2026-11-16 to `../archive/not-working-2026-11-16/features/`.
Blocked areas: GNSS (tied to the modem), NFC (`CONFIG_NFC` off), fingerprint (no secure-world userspace), rear wide/ultrawide camera (need the ISP path).
