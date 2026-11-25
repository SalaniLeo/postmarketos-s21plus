# Building

The repository has no binaries. Every artifact the phone runs is built from the recipes below. Host: Linux x86_64
with clang/LLD 23, `pmbootstrap` 3.12 and its aarch64 chroot. Proprietary firmware is never stored here; the
firmware recipe downloads it.

| Artifact | Source | Build |
|---|---|---|
| Kernel `linux-samsung-p3s` (current r24) | `kernels/r24/` (APKBUILD, config, patches); same recipe in `pmaports/current/linux-samsung-p3s/` | `kernels/r24/build-host.sh all`, then `kernels/r24/package-host.sh` (no sudo), or `pmbootstrap build linux-samsung-p3s` with the pmaports copy |
| `boot.img` + `vendor_boot.img` | kernel apk + DTB | `kernels/tools/make-images.sh <kernel.apk> <base vendor_boot.img> <outdir> [dtb]`; flash steps in `kernels/r23/README.md` |
| Device DTB (`exynos2100-t2s.dtb`, Samsung DTBH container) | `pmaports/current/device-samsung-t2s/exynos2100-t2s.dts`, `pack-dtbh.py` | built by the device APKBUILD: `dtc` + `pack-dtbh.py` |
| `device-samsung-t2s` | `pmaports/current/device-samsung-t2s/` | `pmbootstrap build device-samsung-t2s` |
| `firmware-samsung-t2s` (Wi-Fi, BT, audio; proprietary) | `pmaports/current/firmware-samsung-t2s/APKBUILD` | `pmbootstrap build firmware-samsung-t2s` (fetches the blobs from the LineageOS vendor tree) |
| PanVK Vulkan driver (`libvulkan_panfrost.so`) | `ops/gpu/vulkan/` (Mesa patch series, `candidate/` release patches) | `ops/gpu/vulkan/scripts/build.sh` (or `scripts/build-debian.py --libc musl`), then `ops/gpu/vulkan/pkg/make-apk.sh` copies the driver into `pmaports/current/t2s-vulkan/` and packages it; see `ops/gpu/vulkan/README.md` |
| Vulkan test programs (`t2svk-*`) | `ops/gpu/vulkan/tests/` | `ops/gpu/vulkan/tests/build.sh` |
| Sensor hub helpers (`t2s-accel-bridge`, `t2s-tablet-mode`) | `features/sensorhub/bridge/*.c` | on the phone, see `features/sensorhub/README.md` |
| `iio-sensor-proxy-t2s` | `features/sensorhub/light-proxy/` (driver + patch for iio-sensor-proxy) | on the phone with meson, see its README |
| Camera daemon `t2s-camd`, capture tool `iscap` | `ops/camera/camd/`, `ops/camera/capture/` | see `ops/camera/BUILD.md` and `ops/camera/camd/README.md` |
| Out-of-tree modules (t2s_drm, camera shims, test modules) | `ops/gpu/t2s-drm/`, `ops/camera/*/`, `ops/gpu/polybridge-performance/*/` | `make` against a prepared kernel tree (`SRC=`, `SYMVERS=` in each Makefile) |
| bubblewrap, gtk4.0 forks | `pmaports/current/bubblewrap/`, `pmaports/current/gtk4.0/` | `pmbootstrap build --arch aarch64 <pkg>` |

The full userspace setup (packages, services, GNOME Mobile configuration) is scripted in
[`install-bundle/`](install-bundle/README.md); it expects the built packages in `install-bundle/pkgs/` and the boot
images in `install-bundle/flash/`.

Build caches live outside the repository (`~/.cache/s21plus-kbuild`, `~/.cache/s21plus-vkbuild`,
`~/.local/var/pmbootstrap`); scripts take their location from `$HOME` or an environment variable.
