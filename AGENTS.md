# Guide for coding agents and contributors

## Read first
1. [SECURITY.md](SECURITY.md) - partitions and firmware that must never be touched.
2. [README.md](README.md) status table and [PHONE-RECAP.md](PHONE-RECAP.md) - what works on the device.
3. [BUILDING.md](BUILDING.md) - how every artifact is built; [kernels/README.md](kernels/README.md) - kernel history.

## Device rules
- Never write to EFS, SEC_EFS, CPEFS, BOOTLOADER, PARAM, UP_PARAM or RADIO. Never update the phone to One UI 8.
- Ask the device owner before rebooting, flashing or changing boot configuration. One session touching the phone at a time.
- Speaker amplifier digital volume never above raw 817 (0 dB).
- `sync` after writing files on the phone: a hard reset truncates unsynced files to zero bytes.
- The phone has no scp/sftp: `ssh user@172.16.42.1 'cat > file' < file`.
- Do not `pgrep -f` / `pkill -f` a pattern that also appears in your own ssh command line; match on `comm` (`-x`).
- Hand-built kernel modules must match the running kernel's symbol CRCs (`modprobe --dump-modversions`); never
  put test modules in `/lib/modules` while testing (udev autoloads them).

## Repository rules
- No binaries, firmware, images, raw logs, crash dumps or camera captures in git (`.gitignore` covers them).
  Summarize results in the relevant README instead.
- No personal paths or identifiers: use `$HOME`, `~` or repo-relative paths; no serial numbers, MACs, IMEIs.
- A feature is "working" only after the owner confirmed it on the device; "builds" or "probes" is not "works".
- Status changes go to the README status table and PHONE-RECAP.md; feature detail and rollback to
  `features/<name>/README.md`; kernel builds get a new `kernels/rNN/` directory with a README.
- Plain ASCII in docs and scripts: no smart quotes, em dashes or decorative symbols.
