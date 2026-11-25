# battery-limit: 80% charge limit toggle

Status: **DEPLOYED / WORKING** (2026-11-16 reinstall): CLI verified (on -> knob 80 / "Not charging", off -> 0 / "Full"),
Quick Settings toggle confirmed by the user after a GDM restart. Fix in the extension: `replace_contents` with an empty
Uint8Array failed silently, it now writes one byte to the flag file. Installed by `../autobrightness-toggle/deploy.sh`
(together with the auto-brightness toggle) and by install-bundle phase `quick-settings`.
(2026-11-15 history: extension installed but not scanned by the running shell; UI unverified then.)

## What / why

Charging to 100% all the time is hard on the battery. Samsung's `sec_battery` driver
already has the charge-limit knob:

- `/sys/class/power_supply/battery/batt_full_capacity` — writable `0` (charge to 100%)
  or `1..100` (stop at that capacity). The driver acts on it in
  `sec_bat_check_full_capacity()` (`sb_full_soc.c`): at or above the limit it votes
  `CHARGING_OFF`, and it re-charges when the capacity drops 2 points below the limit.
- The root service `t2s-batlimit` (`/usr/libexec/t2s-batlimit`, packaged in
  `device-samsung-t2s`) watches the user-owned flag file
  `/var/lib/t2s-batlimit/enabled` and writes exactly `80` (flag present) or `0`
  (flag absent), re-applying every 30 s so the setting survives a charger replug
  or a driver reset.

This module adds the missing **UI**: a GNOME Quick Settings toggle and a CLI. Neither
needs root; they only add/remove the flag file. The service keeps the privilege.

## Evidence (tested on the phone, 2026-11-15)

```
# echo 80 > /sys/class/power_supply/battery/batt_full_capacity
sb_full_soc_store_attrs: set full cap(80, NONE)
sec_bat_check_full_capacity : stop charging(100, 80, NONE)
_sec_vote(...): CHGEN (VOTER_CABLE, 2) -> (VOTER_FULL_CAPACITY, 1)
status -> Not charging

# touch /var/lib/t2s-batlimit/enabled   # as user
batt_full_capacity -> 80, status -> Not charging

# rm /var/lib/t2s-batlimit/enabled      # as user
batt_full_capacity -> 0, status -> Full
```

The driver resets `batt_full_capacity` to 0 at boot; the service starts with the
system and re-applies the flag, so the setting persists across reboots.

## Files

- `t2s-batlimit` — CLI: `on` | `off` | `toggle` | `status`. Waits up to 5 s for the
  kernel knob to follow the flag and warns if the service is not running.
- `gnome-extension/` — `t2s-batlimit@local`, a Quick Settings toggle. Reads the flag
  for its state and the knob for the “Service not applying” warning.
- `deploy.sh`, `rollback.sh` — install/remove the CLI and the per-user extension.

## Deploy / rollback

```
features/battery-limit/deploy.sh
t2s-batlimit on
t2s-batlimit status
t2s-batlimit off
```

GNOME 48 cannot load a newly installed local extension live; the Quick Settings
button appears after the next GNOME Shell start (log out/in or reboot). The CLI works
immediately.

Rollback: `features/battery-limit/rollback.sh`. This does not touch the root service;
turn the limit off first (`t2s-batlimit off`) if it should not stay active.

## Packaging later

`device-samsung-t2s`: install `t2s-batlimit` to `/usr/bin` and the two extension files
to `/usr/share/gnome-shell/extensions/t2s-batlimit@local/`. The extension is then
system-wide and must be enabled once per user (GNOME Extensions app or
`gnome-extensions enable t2s-batlimit@local` after the shell has scanned it).

## Native GNOME support investigation (2026-11-15)

The installed GNOME Control Center 51.1 already contains the Battery Charging
section with Maximize Charge and Preserve Battery Health options. UPower 1.91.0
is installed, but the Samsung battery exposes `batt_full_capacity`, with no
standard `charge_control_start_threshold` or `charge_control_end_threshold`
attributes. Native detection therefore needs driver/UPower integration; enabling
an extension does not change that capability.

The native setting lives in Settings > Power. It does not itself add a Quick
Settings tile. The installed control-center binary checks UPower's
`charge-threshold-supported` and `charge-threshold-enabled` properties.

A kernel implementation should expose a writable end threshold backed by the
existing Samsung full-capacity implementation, mapping standard 100 (unlimited)
to Samsung 0. Samsung's restart threshold is fixed at end minus 2; do not claim
independently adjustable start thresholds. Verify the installed UPower version's
handling of an end-only threshold and provide device-specific udev configuration
for its 80% preset (the existing upstream hwdb rule expects DMI, absent here).
The old flag-watching service must relinquish control before UPower owns the
threshold, otherwise it can overwrite native settings every 30 seconds.

No native adapter, kernel change, flash, reboot, or session restart was performed
in this investigation. Native GNOME support remains unimplemented.

References:
- https://upower.freedesktop.org/docs/Device.html
- https://github.com/GNOME/gnome-control-center/blob/main/panels/power/cc-power-panel.c
