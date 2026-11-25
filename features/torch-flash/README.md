# S21+ rear flashlight — working

Implemented 2026-11-15. User confirmed both the physical low-current test
and the GNOME Quick Settings button's on/off behavior. Left off.

2026-11-16 reinstall: deployed again on kernel r22 with `deploy-fresh.sh` (module
/usr/lib/t2s-torch/t2s_torch.ko, vermagic 5.4.302-ProtonPlus-v6.1.0; guarded OpenRC service t2s-torch in the
default runlevel, guard dir /var/lib/t2s-torch with a `ready` marker; /usr/local/bin/t2s-torch; app entry;
extension t2s-flashlight@local). User confirmed it works after a GDM restart/re-login. Low current only
(20/40/60 mA), auto-off after 600 s, LED off at service start. Also in install-bundle phase `quick-settings`.
The old `deploy.sh` below predates the adapter; use `deploy-fresh.sh`.

## What was missing

The shipped leds-s2mpb02 module was present but unloaded. It registers
leds-sec1 and torch-sec1, but its LED brightness callback is compiled out.
Its alternative /sys/class/camera/flash/rear_flash interface is not created
because creation normally comes from the disabled camera stack. The old
plan in this directory assumed that interface would appear at probe.

The minimal led-adapter/t2s_torch.c registers a standard
s21plus:white:torch LED and calls the vendor driver's exported
s2mpb02_led_en API. No raw PMIC writes, camera-stack activation, flashing,
EFS reads, or permission-policy changes were needed. Brightness levels
1/2/3 select 20/40/60mA. No high-current camera-flash modes are exposed.
Starts off; removal and system suspend turn it off through LED core.

## Build and module verification

Built natively on the phone with clang23/lld23, using the exact prepared
kernel headers copied from the existing laptop kernel tree. Build sources
and script: led-adapter/. Native staging:
/home/user/build/t2s-torch/{kernel,led-adapter}.

The native script uses the existing kernel's compiler flags with the
cross-toolchain paths remapped and this small module compiled without
LTO. Module metadata/import CRCs are assembled from the previously
verified phone symbol-version list, plus the shipped LED module's
absolute exported CRC. All four imports matched:

| Symbol | CRC |
| --- | --- |
| module_layout | 0xb4294e4b |
| led_classdev_register_ext | 0x952250c3 |
| led_classdev_unregister | 0x9bf8ff1f |
| s2mpb02_led_en | 0xa69f10ab |

Kernel/vermagic: 5.4.302-ProtonPlus-v6.1.0 SMP preempt mod_unload modversions aarch64.
Do not reuse this artifact with a different kernel/build without rebuilding
and re-verifying all versions. Matching module and compiler/header tools
are for this phone's running build, not a generic installer.

Tested module SHA256:
`7e61cd96014412e408e2b9696622c2a0b9fc674b4546bfca9187a037b099e165`.
Exact tested artifact is saved as led-adapter/t2s_torch.ko.

## Installed controls

- /usr/local/bin/t2s-torch: toggle/off/status/on [20|40|60], with automatic off
  after at most600s. Uses the already-existing sudo authorization, with
  sudo -n; no password prompt or sudoers changes.
- /home/user/.local/share/applications/t2s-torch.desktop: Flashlight app.
- /home/user/.local/share/gnome-shell/extensions/t2s-flashlight@local:
  Quick Settings button. Calls the existing active-session elogind
  SetBrightness(leds, s21plus:white:torch, level) API, reads real LED state,
  and switches off after600s. No new D-Bus or polkit policy.

GNOME48 cannot load this newly installed local extension through its
ReloadExtension API (deprecated/not supported). User explicitly approved
a GDM/GNOME restart; after logging back in, extension is ACTIVE with no
errors. User confirmed button on/off works. Existing rotation and sensor
services remain available. The user's current auto-brightness enablement
preference was left intact after login.

## Startup (explicitly approved)

- Adapter at /usr/lib/t2s-torch/t2s_torch.ko.
- /etc/init.d/t2s-torch, enabled in default runlevel after t2s-dm.
- Guard state /var/lib/t2s-torch: inprogress written+synced before driver
  load, ready created after the LED is verified off, inprogress removed.
  An incomplete startup disables subsequent attempts for manual review.
- Checks exact kernel vermagic; loads shipped leds-s2mpb02 before adapter.
- Startup never turns the light on. Stop switches it off and leaves the
  vendor module loaded.

Live service startup passed; ready exists and no inprogress/disabled marker
remains. No phone reboot was performed; cold-boot/suspend behavior remains
unverified. Adding the new adapter was separately approved before live
loading; persistent startup was separately approved afterward.

## Validation

- Shipped module loaded normally; GNOME stayed alive.
- New module version/CRC checks passed, then explicit user-approved load.
- Eight-second20mA test lit the rear LED, then automatically switched off;
  user confirmed physical output.
- Installed helper's two-second timer verified LED goes1->0.
- Unprivileged active-session LED API succeeded without changing policies.
- User confirmed GNOME Quick Settings on/off. Extension reports no errors.
- Final brightness0; service enabled; sensorhub and light proxy healthy.

## Use and rollback

Use the Flashlight Quick Settings button or app-grid entry.
CLI: `t2s-torch toggle`, `t2s-torch off`, or `t2s-torch on 20 -t 20`.

Disable startup with sudo rc-update del t2s-torch default; stop the service
to force off. Disable t2s-flashlight@local via GNOME Extensions if desired.
Archive the installed custom files if removing them. Keep the packaged
LED driver untouched. No module unload or reboot is required to switch
the light off. Do not unload the vendor driver while the adapter depends
on it. Cold boot is a separate user-coordinated validation step.

The historical deploy.sh/rollback.sh are superseded by the packaged files and
the current feature manifest; do not run them on this GNOME installation.
