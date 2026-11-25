# postmarketOS on the Samsung Galaxy S21+ (Exynos 2100, `samsung-t2s`)

[![postmarketOS](https://img.shields.io/badge/OS-postmarketOS-blue)](https://postmarketos.org/)
[![Exynos 2100](https://img.shields.io/badge/SoC-Exynos%202100-green)](https://en.wikipedia.org/wiki/Samsung_Exynos_2100)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

A downstream postmarketOS port for the **Samsung Galaxy S21+ 5G** (SM-G996B, codename `t2s`, Exynos 2100). It was
the first postmarketOS boot on an Exynos 2100 phone. The kernel is the S21 Ultra (`p3s`) ProtonPlus 5.4 tree
with a set of port patches; the GPU runs on the open Panfrost/PanVK stack, including an experimental Vulkan driver
for the Mali-G78 (Valhall v9, Job Manager) that upstream Mesa does not support.

> **Warning.** Experimental hardware bring-up. Flashing can brick the device and voids Knox permanently. Read
> [SECURITY.md](SECURITY.md) before touching a phone.

## Status (2026-11-25)

| Area | State |
|---|---|
| Boot to GNOME Mobile (GDM), cold boot | Working |
| Display 1080x2400 at 120 Hz, touchscreen | Working |
| Wi-Fi (BCM4375), Bluetooth controller | Working (BT pairing untested) |
| Battery, charging, 80 % charge limit | Working |
| Speaker audio | Working; microphone unverified |
| Accelerometer / autorotate | Working ([sensorhub](features/sensorhub/README.md)); ambient light detected, response not retested |
| Torch, haptics | Working |
| Front camera (PipeWire source, HAL-free) | Working ([camera-front](features/camera-front/README.md)); rear wide/ultrawide not |
| GPU: OpenGL ES 3.1 (Panfrost) | Working, GNOME accelerated |
| GPU: Vulkan 1.4 (PanVK on Mali-G78) | Experimental, not conformant ([ops/gpu/vulkan](ops/gpu/vulkan/README.md)) |
| Steam (arm64 client) + Proton 11 ARM64, D3D11/D3D12 via DXVK/vkd3d-proton | Experimental ([steam-experiment](ops/gpu/steam-experiment/README.md)); Poly Bridge 2 and Deep Rock Galactic run; Cyberpunk 2077 loads but is memory-bound |
| USB-C display output (3440x1440 extended desktop) | Working ([displayport](ops/displayport/README.md)) |
| Flatpak, SSH over USB, zram writeback to flash | Working |
| Modem (calls, SMS, data), GPS, NFC, fingerprint | Not working / not started |
| Suspend | Unverified on the current install |

Details: [PHONE-RECAP.md](PHONE-RECAP.md) (device recap), [features/INDEX.md](features/INDEX.md) (feature modules),
[kernels/README.md](kernels/README.md) (kernel registry).

## Repository layout

| Path | Contents |
|---|---|
| [`kernels/`](kernels/README.md) | One directory per kernel build (`r7` ... `r24`): APKBUILD, config, patches, README with test results |
| [`pmaports/current/`](pmaports/current) | Package recipes: `device-samsung-t2s`, `linux-samsung-p3s`, `firmware-samsung-t2s`, `t2s-vulkan`, `bubblewrap`, `gtk4.0` |
| [`install-bundle/`](install-bundle/README.md) | Scripted install of the whole system, phase by phase |
| [`features/`](features/INDEX.md) | Feature modules with deploy and rollback scripts |
| [`ops/gpu/`](ops/gpu) | PanVK driver patches and tests, t2s_drm, Steam/Proton setup, performance work |
| [`ops/camera/`](ops/camera/README.md), [`ops/displayport/`](ops/displayport/README.md) | Camera bring-up, USB-C display output |
| [`scripts/`](scripts) | Userspace reinstall notes, GNOME Mobile configuration, helper sources |
| [`patches/`](patches) | Standalone patches |

## Getting started

1. Read [SECURITY.md](SECURITY.md): partitions that must never be touched, firmware you must not update to.
2. Build the kernel, images and packages: [BUILDING.md](BUILDING.md). The repository contains no binaries or
   firmware.
3. Flash and install: [install-bundle/README.md](install-bundle/README.md). Boot images are header v3 and are
   flashed with heimdall, not pmbootstrap:

   ```bash
   heimdall flash --BOOT boot.img --VENDOR_BOOT vendor_boot.img --VBMETA vbmeta-disabled.img
   ```

4. Connect over USB networking: `ssh user@172.16.42.1`.

## Device facts

| Item | Value |
|---|---|
| Model | Samsung Galaxy S21+ 5G, SM-G996B (`t2s`) |
| SoC | Exynos 2100; GPU Mali-G78 MC14 |
| Stock firmware tested | Android 15 / One UI 7.0 (One UI 8 removes bootloader unlocking) |
| Panel | S6E3FAB, 1080x2400, command-mode DSI |
| Kernel | Linux 5.4.302 (ProtonPlus, `linux-samsung-p3s`) |
| Userspace | postmarketOS edge, GNOME Mobile 48, OpenRC + elogind |

## Help wanted

Modem and telephony, GPS, the rear camera ISP path, suspend, and upstreaming the Mali-G78 PanVK work.
See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

Original work in this repository (scripts, tools, documentation, package recipes) is under the [MIT License](LICENSE).
Files derived from other projects keep their project's license:

- Kernel patches, the device tree source and out-of-tree kernel modules: GPL-2.0 (Linux)
- Mesa / PanVK patches: MIT (Mesa)
- GNOME Shell overlay files under `scripts/gnome-mobile/` and `install-bundle/files/gnome/`: GPL-2.0-or-later
- iio-sensor-proxy patch and driver under `features/sensorhub/light-proxy/`: GPL-3.0 (iio-sensor-proxy)

Proprietary firmware is not distributed; `firmware-samsung-t2s` downloads it from its upstream location.

## Contributors

- [SalaniLeo](https://github.com/SalaniLeo): port author and maintainer, device testing
- Claude (Anthropic): AI pair programmer for kernel and driver patches, packaging and documentation

## Credits

- [andersabra/samsung-p3s-postmarket-port](https://github.com/andersabra/samsung-p3s-postmarket-port): the
  S21 Ultra port and kernel package this port started from
- [ProtonKernel](https://github.com/ProtonKernel/Proton): the downstream kernel tree
- [Exynos-2100](https://github.com/Exynos-2100): LineageOS device and vendor trees (firmware source)
- [JimVulkan/mali-panvk](https://github.com/JimVulkan/mali-panvk) and Mesa: PanVK base
