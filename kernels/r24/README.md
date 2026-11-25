# r24 - panfrost: null-address scratch page, 8 GB GPU VA, job timeout parameter

- Status: **modules INSTALLED 2026-11-25 (apk), kernel image NOT flashed** - the phone boots the r23 boot.img with the
  r24 modules (all CRCs equal, see below). Flashing r24 images is optional (same vmlinux sources, banner `#25`).
- Built: 2026-11-25 on the host (`./build-host.sh all`, `./package-host.sh`), tree ~/.cache/s21plus-kbuild/r24.
- Change vs r23: one patch, `patches/panfrost-t2s-nullwin-va.patch` (APKBUILD `source=` last):
  - `null_window_kb` (default 32768): one zeroed scratch page per MMU context mapped over GPU VA [0, 32M), which
    drm_mm never hands out. Accesses through null raw addresses (D3D12 null root UAVs) no longer stall a job on an
    unhandled translation fault until the scheduler timeout (Cyberpunk 2077: WRITE faults at VA 0x0/0x100 from
    compute, one GPU reset every 0.6 s, game crash). 0 = off (upstream behaviour).
  - `va_gb` (default 8, 4-256, clamped to the MMU input size): per-process GPU VA. Upstream is 4 GB; Cyberpunk got
    `CREATE_BO` -ENOSPC at 3.09 GB of buffers. Buffers are placed bottom-up, so only a process that outgrows 4 GB
    gets addresses above it. Mesa still assumes 4 GB (`PANFROST_KMOD_VA_END`, heap capped at 3.3 GB); allocations
    work because the kernel picks the address.
  - `job_timeout_ms` (default 500 = upstream): scheduler timeout, settable for diagnosis.
- Config delta vs r23: none. Modules: 263. Module.symvers (symbol + CRC) identical to r23, and every module's import
  CRCs identical to the r23 tree, so the r24 modules load on the r23 kernel. New panfrost imports
  (__alloc_pages_nodemask, __free_pages, dma_direct_map_page, dma_direct_unmap_page) are exported by r23 vmlinux.

| File | sha256 |
|---|---|
| linux-samsung-p3s-5.4.302-r24.apk | 2dea27f1bfd68ddbc928299d36e20bdfbb7f95a442a132dff33e233fe33bb2be |

Images (only if flashing): `../tools/make-images.sh linux-samsung-p3s-5.4.302-r24.apk ../r07/pmbootstrap-images/vendor_boot.img images $PWD/../r18/exynos2100-t2s.dtb`, then flash as in ../r23/README.md.

## Test result (2026-11-25)
- After apk install + reboot: panfrost parameters va_gb=8, null_window_kb=32768, job_timeout_ms=500; GDM up;
  `ops/gpu/vulkan/tests/run-phone.sh` 23/23, no GPU fault lines.
- Same code hand-loaded before packaging (run log: ../features/zram-writeback/README.md): Cyberpunk 2077 ran 10+ min
  with 0 GPU faults and no crash (before: crash at 167-308 s). It is memory-bound there (~1 frame per minute):
  4.3 GB pinned GPU memory + 6.3 GB game CPU memory on 7.2 GB RAM.

## Rollback
`scp ../r23/linux-samsung-p3s-5.4.302-r23.apk` to the phone, `sudo apk add --allow-untrusted` it, reboot.
