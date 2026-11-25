# zram-writeback: zram flushes cold pages to the old SUPER partition

Status: **INSTALLED by hand 2026-11-25** (not in device package yet). Service `t2s-zram-wb` (default runlevel).

## What
- SUPER (`/dev/sda28`, 10.9 GB, old wiped rootfs) = ext4 label `t2s-zramwb`, mounted at `/var/lib/t2s-zramwb`.
- `zram-wb.img`: 4 GB sparse file -> `losetup --direct-io=on` -> zram0 `backing_dev`. Recreated every boot.
  Samsung's zram (CONFIG_ZRAM_LRU_WRITEBACK) only works with a LOOP backing device: `fallocate_block()` and
  `is_bdev_avail()` cast `bd_disk->private_data` to `struct loop_device`. A raw partition would crash the kernel.
  `is_bdev_avail` also stops writeback when the filesystem has < 1 GB free.
- `swapfile`: 5 GB plain swap, priority 100 (zram 300). Needed because zram disksize is forced to 4 GiB by
  CONFIG_ZRAM_SIZE_OVERRIDE (whatever is written to `disksize`), so writeback frees RAM but adds no capacity.
- `t2s-zram-wbd` daemon: every pass `echo idle > writeback` (slots idle since the last pass, packed compressed by
  Samsung's `zram_comp_writeback`), then `echo all > idle`. 10 s passes when the zram RAM pool >= 768 MB, else 120 s.
  The kernel's own `zram0_wbd` thread (balance ratio 25 %) also runs. `writeback_limit_enable` is set to 0
  (init_lru_writeback enables it with budget 0). Log: `/var/log/t2s-zram-wbd.log` (root only).
- Total swap 9.2 GB. pmOS `postmarketos-zram-swap` still runs first; this service reconfigures zram0 after it.

## Results
- 5.4 GB memory hog: zram RAM pool 1.08 GB -> 0.41 GB after one pass (730 MB compressed to flash), no OOM kill.
  (`heaviest_task_rss` lines in dmesg are a Samsung diagnostic, not an OOM kill.)
- Cyberpunk 2077 (2026-11-25, gamescope session, driver r16): load got through memory without OOM or reboot.
  Peak: zram 4 GB full, swapfile 1.6 GB, Unevictable/Shmem 3.6 GB (pinned GPU BOs), PSI full avg10 31 %, recovered to 0.
  The game then CRASHED (CrashInfo.json isOom=false, 308 s) from GPU hangs, not memory: from dmesg 759 s, 167
  `gpu sched timeout, js=1 ... status=0x8` (job still ACTIVE at the 500 ms limit, hard-coded in panfrost_job.c)
  each followed by a WRITE translation fault at VA 0. Crash handler then idles forever (0 CPU, pipe_read).
  Memory log: `/home/user/zramwb-memlog.txt` (`memlog.sh`).

## Files
`t2s-zram-wb.initd` (-> /etc/init.d/t2s-zram-wb), `t2s-zram-wbd` (-> /usr/local/sbin/), `memlog.sh`.
Install: format SUPER once (`sudo mkfs.ext4 -q -F -L t2s-zramwb -m 0 /dev/disk/by-partlabel/super`), then `./deploy.sh`.
Rollback: `./rollback.sh`.

## Rollback
`sudo rc-service t2s-zram-wb stop; sudo rc-update del t2s-zram-wb; sudo rc-service postmarketos-zram-swap restart`
(stop swaps everything back to RAM first; do it with little swap in use).

## Follow-up 2026-11-25: GPU fixes that got Cyberpunk past loading (hand-installed panfrost.ko)
Now packaged as kernel r24 modules (`kernels/r24/`, defaults in code, no modprobe.d file). Test runs used patch on r23 (module `kernels/r23/hand-modules/panfrost-nullwin-va.ko`,
CRCs/imports checked against the running r23 kernel; original backed up as `/home/user/panfrost-r23-backup.ko`).
During the test runs (file removed with r24): `/etc/modprobe.d/t2s-panfrost-timeout.conf`: `options panfrost job_timeout_ms=5000 null_window_kb=32768 va_gb=8`.
| Run | Change | Result |
|---|---|---|
| 1 | zram writeback only | crash 308 s: compute jobs WRITE-fault at VA 0x0/0x100, 167 timeouts (500 ms) |
| 2 | job_timeout_ms=5000 | still hangs (35 timeouts at 5 s): real hang, not slow jobs |
| 3 | null_window_kb=32768 (scratch page over the never-allocated VA [0,32M)) | 0 faults, 2 timeouts; crash 167 s |
| 4 | Proton log | `CREATE_BO failed (err=28)` ENOSPC, `panvk: BO alloc failed: size 64 MiB, heap used 3090 MiB` -> 4 GB VA full |
| 5 | va_gb=8 | ran 10+ min, no crash/fault/OOM, 3 timeouts; GPU pinned 4.3 GB, game 2.2 GB RSS + 4.1 GB swapped, PSI full ~50 % (thrashing) |
Null faults are most likely D3D12 null root UAVs (raw VAs, no bounds check); CTS robustness2 null_descriptor shows no
faults (storage_image/storage_texel_buffer null cases FAIL on values, pre-existing). Mesa still reports a 4 GB VA
(`PANFROST_KMOD_VA_END`) and caps the heap at 3.3 GB; allocations work because the kernel picks addresses.
The temporary Proton log settings were moved to /home/user/steam-exp/archive/2026-11-25-proton-log-settings/.
