# Phone recap - Samsung Galaxy S21+ (SM-G996B, `t2s`) running postmarketOS

**Last updated:** 2026-11-20 (Steam performance investigation; existing GPU USB-C output and automatic desktop/mobile switching remain as documented).

## Steam performance (2026-11-20)

- Poly Bridge 2 replay capture was the main simulation bottleneck: GPU texture readback plus scalar pixel conversion in FEX-generated code.
  Replays off, Medium shadows and Default AA reached about 84 swap submissions/s, p95 13.9 ms, in a 1280x720 headless physics test.
  Rates are not physical panel presentation measurements. Original Debian Mesa 26.1.6 and normal Unity renderer retained.
- Firmware timer frequency reads required a reversible r23 module using existing kernel timer traps. Steam's launcher now loads the tested module
  from `/home/user/steam-exp/compat`, with kernel version/hash checks. No boot image, clock maximum, thermal trip or security policy changed.
- [Full benchmark evidence, other driver experiments, limits and recovery](ops/gpu/polybridge-performance/README.md).

## USB-C display output (2026-11-19)

- Odyssey G85SD detected through the USB-C adapter; vendor DP link training already worked.
  Started the previously idle DECON2 output via `/dev/fb3` and mirrored `/dev/fb1`
  using a userspace helper. Live picture and corrected colors confirmed by the user.
- Subsequently replaced mirroring with an independent **3440x1440@60** GNOME virtual
  monitor forwarded through PipeWire to DECON2. Physical timing is 59.972616 Hz;
  user confirmed separate desktop and correct colors. Positioned to the right of
  the phone, scale 1. Output now uses Panfrost GPU DMA-BUF capture and GPU rendering
  into private scanout buffers, without a CPU frame copy. External monitor becomes
  primary to select GNOME desktop layout. User confirmed stable movement/text after
  fixing cursor-only buffer handling and shader precision.
- Installed `/usr/local/bin/t2s-dp-extended` with start/stop commands; old 720p mirror
  retained as `/usr/local/bin/t2s-dp-output`. Manual startup and limitations in
  `ops/displayport/README.md`. A per-user GNOME autostart watcher now handles cable
  events. User confirmed automatic mobile layout on unplug and external desktop
  layout on reconnect. No system boot service, reboot, flash or kernel change.
  Reconnect cable before changing between 720p and native modes (vendor transmitter
  otherwise retains old timings). Autostart was also observed in a new graphical
  session. Cold-boot autostart and display audio unverified.

## Sensor hub recovery (2026-11-18)

- Fixed a startup race that accepted the `env`/`chroot` launcher as the running `lhd`
  daemon, then falsely reported daemon exit during exec. The guard had kept sensors
  disabled since November 17. Also prevented duplicate bridge/tablet processes during exec.
- Installed the corrected supervisor and verified a full userspace service restart,
  30-second readiness guard, fresh accelerometer events, proxy orientation detection,
  and `PanelOrientationManaged=true`. No module unload or reboot was performed.
- Rotation lock remains on and automatic brightness remains off at the user's request.
  Ambient light is detected; changing-light response was not retested. Cold boot of the
  fix remains unverified. Details: `features/sensorhub/README.md`; evidence:
  `ops/logs/2026-11-18-sensor-repair/`.

## Speaker recovery (2026-11-18)

- Before recovery: no ALSA sound cards, `T2S_AUDIO=no`, and a preserved audio guard failure marker.
  The service misleadingly reported started while disabled. The available previous-boot panic was in
  `dpu` removal (`fb_destroy_modelist`), not the audio driver; the original interrupted audio startup
  cannot be attributed conclusively from that evidence.
- Re-ran the existing guarded audio helper with trace logging. ABOX firmware booted (`OWI0`), and
  UnboundPrince/aboxvdma/aboxdump registered. Restarted PulseAudio after clients began reporting
  `Connection terminated`; the exact PulseAudio failure cause is unknown.
- Played a three-second low-volume test through the Speakers sink. The user confirmed the beeps
  were clear. Both amplifier digital-volume controls remained at raw 790 (below the 817 ceiling),
  with the protection DSP path retained.
- The five-minute guard passed (`t2s-audio: survived 300 s`), removed `inprogress`, and the final
  check still showed the Speakers sink available and unmuted. Evidence:
  `ops/logs/2026-11-18-audio-repair/final-status.txt`.
- Restored `T2S_AUDIO=yes` for future boots; the service is already enabled in the default runlevel.
  Preserved the failure marker and previous configuration in
  `/var/lib/t2s-audio/reviewed-20261118/`. Startup trace: `/var/log/t2s-audio-repair.log`.
  Audio is unmuted at a low user volume. No reboot was performed, so startup after reboot is unverified.


> **2026-11-16 - REINSTALLED.** A camera kernel build (r16) stopped the phone booting; everything was
> reflashed, the kernel rebuilt from zero (r7 baseline) with all 11 old patches re-added (r19-r22), and the
> userspace reinstalled step by step. The whole install is reproducible with
> [`install-bundle/`](install-bundle/README.md). Kernel history: [`kernels/HANDOFF.md`](kernels/HANDOFF.md).
> This file lists only what works on the current install; everything else is summarized under "Not working / archived".

---

## The device

| Item | Value |
|---|---|
| Model | Samsung Galaxy S21+ 5G, SM-G996B, `t2sxeea` |
| SoC | Exynos 2100 (s5e9840) |
| Stock firmware | G996BXXSJHZC2, Android 15 / One UI 7.0 |
| Bootloader | **Unlocked** 2026-11-13 - **Knox tripped permanently** |
| Rule | Never update to One UI 8 (Samsung removed bootloader unlock there). Never touch EFS/SEC_EFS/CPEFS/BOOTLOADER/PARAM/UP_PARAM/RADIO. |
| Kernel | `linux-samsung-p3s` 5.4.302-ProtonPlus-v6.1.0 **r23** (#24, GPU hang fixes + t2s_drm 1.4 TE sync), boot + vendor_boot from `kernels/r23/images` (r18 DTB), flashed 2026-11-18; rollback r22 (`kernels/r22`) |
| Userspace | postmarketOS edge, **GNOME Mobile 48 via GDM** (t2s-dm), OpenRC + elogind, device-samsung-t2s **16-r1**, firmware-samsung-t2s **3-r0** |
| Rootfs | USERDATA (unencrypted, loop rootfs from `images/rootfs-sparse.img`), flashed with heimdall by the user |
| SSH | `user@172.16.42.1` over USB RNDIS (OpenSSH, not dropbear), passwordless sudo for `user` |

---

## Working now (verified on the reinstall, 2026-11-16)

| Feature | Evidence |
|---|---|
| Boot, cold boot of the whole stack | Reboot verified 14:42: display, Wi-Fi, BT, GDM, GPU, sensors came up by themselves; no bootloop |
| Display | t2s_drm KMS 1080x2400 @ 120 Hz, `/dev/dri/card0`; colours confirmed correct by the user (swap_rb=1, r22); software vblank on |
| USB-C display output | GPU extended desktop at native 3440x1440@60; stable text/movement, automatic desktop layout on reconnect and mobile layout on unplug user-confirmed 2026-11-19; see `ops/displayport/README.md` |
| Touch | slsi_ts / sec_touchscreen; stuck-cursor fix (udev rule) confirmed by the user |
| Wi-Fi | BCM4375 `dhd_bcm4375`: scan + connect (password typed by the user via nmcli --ask), wlan0 up |
| Bluetooth | hci0 present (btattach via t2s-bluetooth); pairing/audio not tested |
| GNOME Mobile + GDM | user logged in on the GDM greeter; on-screen keyboard works, logout and PIN keypad overlays restored |
| Icons + wallpaper | fixed by patched bubblewrap 0.13.1-r100 (glycin sandbox on kernel 5.4) |
| GPU acceleration | Panfrost on Mali-G78 via Mesa 26.3 + t2s-mesa-g78; `eglinfo -B` renderer "Mali-G57 MC14 (Panfrost)" (G78 relabelled as the G57 table entry: expected), gnome-shell without llvmpipe |
| polkit | fixed (polkitd started as user polkitd); `pkcheck` no longer says "Process not found" |
| Autorotate | User confirmed rotation on November 16. Sensor startup repaired November 18; fresh accelerometer data and GNOME orientation capability verified. Rotation lock on by user preference; cold boot of fix unverified |
| Ambient light / auto-brightness | Custom proxy detects ambient light after November 18 recovery; automatic brightness off by user preference. Physical light response last user-confirmed November 16; `T2S_LIGHT_SCALE=1.5` |
| Flatpak | installed, icon sync autostart; no remote/apps added |
| GTK4 touch fix | gtk4.0 4.24.1-r1 (label touch no-select) installed |
| Audio (speakers, verified 2026-11-18) | ABOX DSP booted (OWI0), cards UnboundPrince/aboxvdma/aboxdump; PulseAudio Speakers output unmuted, clear test beeps confirmed by the user. Protection DSP retained, amp digital volume raw 790. Microphone unverified; see recovery notes above |
| Battery + 80% charge limit | capacity/status readable; t2s-batlimit service + CLI: on -> knob 80 / "Not charging", off -> 0 / "Full" (verified); Quick Settings "Battery protection" toggle works (user confirmed) |
| Flashlight / torch | t2s_torch LED adapter + guarded t2s-torch service (starts off), CLI, Quick Settings "Flashlight" toggle: user confirmed; 20/40/60 mA, auto-off 600 s |
| Auto-brightness toggle | Quick Settings "Auto Brightness" extension switches ambient-enabled: user confirmed |
| Vulkan (experimental, 2026-11-18) | apk `t2s-vulkan` + `-icd` + `-debug` 26.3.0_git20261118-r5: patched PanVK 0001-0021 (release) is the system Vulkan driver, `vulkaninfo` = "Mali-G78 MC14", 23/23 own tests, CTS smoke 828/0 fails, multiview + tiler-heap + memory-budget fixed, 76 min real-session soak (GTK4 on Vulkan incl. iconscroll, Zink, vkcube, vkmark, Waydroid + 2.2 GB swap) with 0 GPU faults. The iconscroll fault was an exit with GPU jobs queued (r22 frees page tables under running jobs); the driver now drains its queues on SIGINT/SIGTERM/SIGHUP and exit(). GTK4 (host and Flatpak) kept on GL (`GSK_RENDERER=gl` in /etc/environment + Flatpak override): Vulkan showed stale frames in GNOME Software (fixed by 0021), and with the fix GTK on Vulkan is slower than GL on heavy scrolling (iconscroll 7 vs 13 fps). Per app: `GSK_RENDERER=vulkan APP`. Rollback `sudo apk del t2s-vulkan-icd`; see ops/gpu/vulkan/README.md |

---

## Not working / archived
- Not working or not tested on the current install: microphone and separate earpiece playback, suspend
  (never with the sensor hub), sustained GPU load, GTK4 on Vulkan as the default (slower than GL with correct sync, see ops/gpu/vulkan/README.md "Soak" 7), camera (kept off: r16 with camera modules in the ramdisk
  bootlooped), modem/calls/SMS/data, GPS, NFC, fingerprint, haptics, keyring/lock-screen PIN flow not separately re-verified.
- Features that worked only on the old install (before 2026-11-15 19:27) or were never verified (haptics, display colour,
  MTP, OTG, OOM guard, Waydroid, fingerprint, ...), plus superseded research (audio/, drm-wrapper/, gpu-research/) and
  debug images, were moved to `archive/not-working-2026-11-16/`.
- Never possible (Knox tripped / proprietary): Samsung Pay/Pass/Knox/Secure Folder, DeX as a Samsung experience,
  Samsung apps and cloud, Widevine L1.

---

## Safety rules
- **Never update to One UI 8** (no bootloader unlock there). Stay on One UI 7.
- **Never touch EFS, SEC_EFS, CPEFS, BOOTLOADER, PARAM, UP_PARAM or RADIO.**
- **Never exceed raw 817 (0 dB)** on the speaker amplifiers.
- Never put untested kernel modules in `/lib/modules` (udev autoload -> bootloop); `sync` before reboot/flash.
- Never rmmod the sensor hub modules.
- Avoid DVFS above 858 MHz until GPU stability is validated.
- See [`SECURITY.md`](SECURITY.md).

---

## Open items
1. Verify audio startup after an owner-initiated reboot; speaker playback is confirmed on 2026-11-18.
2. Suspend/resume with the sensor hub loaded.
3. Sustained GPU load (glmark2) and thermals.
4. Camera: only as rootfs modules loaded by hand, one driver at a time, never in the ramdisk.
5. Optional features from the archive (haptics, display colour, MTP...) only after re-verifying each.
6. Package the userspace fixes (device package 17: UCM "Speakers", Pulse rename, polkit, overlays).
7. Start the sensor stack earlier to shorten the ~1.5 min autorotate delay after boot.

---

**Bottom line (2026-11-16):** kernel r22 + reinstalled userspace boots cold into GNOME Mobile via GDM at
1080x2400/120 Hz with Panfrost acceleration, touch, Wi-Fi, Bluetooth (hci0), autorotate, auto-brightness,
polkit, Flatpak, torch and the 80% charge limit (Quick Settings toggles); speaker playback was subsequently recovered and user-confirmed on 2026-11-18. Vulkan is installed as an experimental system driver (GTK4 stays on GL). Missing: camera, modem, GPS, NFC;
suspend and sustained GPU load untested.
