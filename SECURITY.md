# Security Policy

## Supported Versions

This is an experimental postmarketOS port for the Samsung Galaxy S21+ (t2s).
Security support is not guaranteed for any version.

## Reporting a Vulnerability

If you discover a security issue in this port, please report it by opening a
private issue or contacting the maintainer directly. Do not disclose
vulnerabilities publicly until they have been addressed.

## Security Considerations for This Port

- **Knox is tripped** on this device and cannot be restored. Knox-dependent
  features (Samsung Pay, Secure Folder, Samsung Pass, Digital Key) are
  permanently unavailable.
- **Bootloader is unlocked** — this is required for postmarketOS but means
  the device does not have Samsung's secure boot chain.
- **Rootfs is unencrypted** — postmarketOS runs from an unencrypted partition
  on USERDATA. Full-disk encryption is not yet implemented.
- **No SELinux policy** — the kernel runs in permissive/disabled mode for
  postmarketOS.
- **Speaker playback was confirmed on 2026-11-18** at low volume; audio is enabled and unmuted.
  Keep the protection DSP active and never exceed raw 817 on either speaker amplifier.
  The audio stack remains experimental; startup after a subsequent reboot has not been tested.
- **Suspend is untested** on the current install (sensor hub and new kernel); do not rely on it.
- **No verified boot** — the bootloader is unlocked, so a compromised boot
  image cannot be detected by the device.

## Hardware Warnings

- **Never touch EFS, SEC_EFS, CPEFS, BOOTLOADER, PARAM, UP_PARAM, or RADIO
  partitions.** These contain IMEI, modem calibration, and other
  device-critical data. Damaging them can permanently brick the device.
- **Never update to One UI 8** — Samsung removed bootloader unlocking in
  One UI 8, making it impossible to return to postmarketOS or even unlock
  the bootloader again.
