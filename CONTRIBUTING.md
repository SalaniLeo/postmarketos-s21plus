# Contributing to the Galaxy S21+ (t2s) postmarketOS Port

Thank you for your interest in contributing to this postmarketOS port for the Samsung Galaxy S21+ (SM-G996B, codename `t2s`, Exynos 2100).

## How to Contribute

### 1. Read the documentation first

Before making any changes, read these files in order:

1. [`BUILDING.md`](BUILDING.md) - how to build every artifact; the repository holds no binaries
2. [`PHONE-RECAP.md`](PHONE-RECAP.md) - the authoritative working / partial / broken summary for the device
3. [`SECURITY.md`](SECURITY.md) - hardware safety rules
4. [`features/INDEX.md`](features/INDEX.md) - feature modules and their deploy scripts
5. [`README.md`](README.md) - quick status and repository map

### 2. Understand the constraints

This is a hardware bring-up project with strict safety rules:

- **NEVER** touch EFS, SEC_EFS, CPEFS, BOOTLOADER, PARAM, UP_PARAM, or RADIO partitions.
- **NEVER** update the phone to One UI 8 (bootloader unlock was removed).
- **Ask before rebooting or flashing** - the phone is the owner's device, not a spare test unit.
- **One phone-touching session at a time.**
- `scp` does not work; use `ssh user@172.16.42.1 'cat > f' < local`.
- Never exceed raw 817 (0 dB) on the speaker amplifiers.

### 3. Working on changes

Progress is tracked in the documentation, not in per-task agent files:

- Device status: [`PHONE-RECAP.md`](PHONE-RECAP.md)
- Feature detail and deploy/rollback steps: `features/<feature>/README.md`
- Raw session evidence (dmesg, traces, logs) stays local and out of git; put the conclusions in a README

When you finish work:

1. Update the relevant status row in [`PHONE-RECAP.md`](PHONE-RECAP.md) (green working / yellow partial / red broken).
2. Update the matching row in the README status table if the front page is affected.
3. Record technical details, how to revert, and open items in the feature's README.
4. Only mark something "working" if it was verified on the device by the owner.

### 4. Where to put findings

- Feature-specific findings: `features/<name>/README.md`
- Overall status changes: [`PHONE-RECAP.md`](PHONE-RECAP.md)
- Raw logs and command output: keep them local (`ops/logs/` is ignored); quote the relevant lines in a README
- Safety-relevant behaviour: [`SECURITY.md`](SECURITY.md)

Agent memory and session notes are not part of this repository; see [`AGENTS.md`](AGENTS.md).

### 5. Pull requests

1. Fork the repository
2. Create a feature branch from `main`
3. Make your changes
4. Update [`PHONE-RECAP.md`](PHONE-RECAP.md) and the README status table if behaviour changed
5. Submit a pull request with a clear description of what changed and how to test

## What NOT to contribute

- Proprietary firmware blobs (Samsung ABOX, DSP, modem, Wi-Fi/Bluetooth firmware)
- Boot images, rootfs images, or other binary build artifacts
- User-specific paths, passwords, or private keys
- Build caches or chroot directories

## Questions?

Open an issue or start a discussion in the repository.
