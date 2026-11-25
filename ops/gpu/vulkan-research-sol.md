# Vulkan implementation research

- Collection date: 2026-11-17, Europe/Rome.
- Scope: read-only SSH to `user@172.16.42.1` and local artifact inspection. Only this host report was created. No phone installation, file creation, setting change, module load, graphics workload, or Vulkan initialization was requested by these commands.
- Labels: **Observed** = captured live or local filesystem output; **Source** = inspected source/document contents; **Hypothesis** = inference or proposed implementation direction, not verified behavior. UNKNOWN means evidence was not obtained.
- Completion: partial. The final SSH batch returned exit code 1 during its final cache-directory listing. The returned output was truncated; the precise error text and which cache path caused it are UNKNOWN. Per AGENTS.md, diagnostic work stopped after this failure. No retry or workaround was attempted.
- Evidence limits: `graphic-driver.md` was requested with `cat`, but its returned output was truncated. Relevant captured portions were reviewed; this does not assert that every line was reviewed. The archived Vulkan README, APKBUILD, ICD, wrapper and selected patch lines were captured. The complete 86,765-byte patch was not reviewed.

## 1. Current phone Vulkan packages and files

| Label | Item | Finding |
|---|---|---|
| Observed | Kernel identity | `Linux s21plus 5.4.302-ProtonPlus-v6.1.0 #23-postmarketOS SMP PREEMPT Mon Nov 16 11:43:15 UTC 2026 aarch64 Linux` |
| Observed | Loader package | `vulkan-loader-1.4.360-r0` installed |
| Observed | Loader library | `/usr/lib/libvulkan.so.1` and `/usr/lib/libvulkan.so.1.4.360` present |
| Observed | Mesa | `mesa`, `mesa-dri-gallium`, `mesa-egl`, `mesa-gbm`, `mesa-gl`, `mesa-gles`: all `26.3.0-r0` |
| Observed | libdrm | `libdrm-2.4.134-r0` |
| Observed | Vulkan drivers/tools | Installed-package listing contained no `mesa-vulkan-*`, `vulkan-tools`, or Vulkan validation-layer package |
| Observed | PanVK driver files | Search under `/usr/lib`, maximum depth 3, returned no `libvulkan_panfrost.so` or other `libvulkan_*.so` |
| Observed | Other Vulkan libraries | `/usr/lib/libgstvulkan-1.0.so.0.2809.0` and `.so.0`; `/usr/lib/girepository-1.0/Vulkan-1.0.typelib`, `GstVulkanXCB-1.0.typelib`, `GstVulkanWayland-1.0.typelib`, `GstVulkan-1.0.typelib` |
| Observed | System ICD search | Initial `find /usr/share/vulkan /etc/vulkan /usr/lib -maxdepth 3 ...` returned no ICD JSON files. Missing-directory diagnostics were suppressed in that search. |
| Observed | Vulkan commands | Neither `vulkaninfo` nor `vkcube` resolved through `command -v` |
| Observed | Native diagnostics | Neither `modetest` nor `drm_info` resolved through `command -v` |
| Observed | Exact directory presence | `/usr/share/vulkan/icd.d` and `/etc/vulkan/icd.d` presence is UNKNOWN: later explicit checks were outside the retained part of the truncated output |
| Observed | Other loader environments | Flatpak and Android Vulkan inventories, environment overrides and user ICD files: UNKNOWN; not established by the retained host-native search |

- Hypothesis: a loader alone cannot provide hardware Vulkan; a compatible PanVK driver and ICD registration/selection are needed. Nothing in this snapshot proves that installing the repository PanVK package would support this G78/kernel combination.
- Observed method: `apk info -v`, bounded filesystem search, command discovery and `apk policy`; no `vulkaninfo` or driver initialization was run.

## 2. DRM nodes, ownership and kernel interface

| Label | Node | Device number | Permissions and owner | Captured association |
|---|---|---|---|---|
| Observed | `/dev/dri/card0` | `226:0` | `crw-rw----`, uid 0, gid 27 | `/sys/class/drm/card0/device/driver` resolves to `/sys/devices/platform/t2s_drm/driver`; `MODALIAS=platform:t2s_drm` |
| Observed | `/dev/dri/card1` | `226:1` | `crw-rw----`, uid 0, gid 27 | `/sys/bus/platform/drivers/panfrost`; `DRIVER=panfrost` |
| Observed | `/dev/dri/renderD128` | `226:128` | `crwxrwxrwx`, uid 0, gid 27 | `/sys/bus/platform/drivers/panfrost`; `DRIVER=panfrost` |

- Observed: both Panfrost nodes report `OF_NAME=mali`, `OF_FULLNAME=/mali@18500000`, `OF_COMPATIBLE_0=arm,mali`, and `MODALIAS=of:NmaliT(null)Carm,mali`.
- Observed: SSH identity is uid/gid 10000 (`user`), supplementary gids 10 (`wheel`), 28 (`netdev`), 102 (`plugdev`). Gid 27 was not in the captured identity. ACLs were not queried; their effect is UNKNOWN. The render node's world permission bits permit access by mode.
- Observed: guarded reads of `/sys/module/panfrost/version`, `srcversion` and `uevent` produced no values. This does not establish a DRM uAPI version.
- Observed: a broad `sudo -n dmesg` filter captured module-list lines containing `panfrost`, `gpu_sched`, `t2s_drm(O)` and `mali_kbase`. Module presence does not establish ownership; the sysfs associations above establish the captured DRM owners. The broad filter and output truncation prevented a useful retained driver-version message.
- Observed: actual `DRM_IOCTL_VERSION` result, Panfrost DRM major/minor/patchlevel and driver date are UNKNOWN. No ioctl query was executed.
- Observed: actual `DRM_IOCTL_GET_CAP` syncobj, timeline-syncobj, PRIME and related capability values are UNKNOWN.
- Observed: actual `DRM_IOCTL_PANFROST_GET_PARAM` values and supported parameter IDs are UNKNOWN. No GPU feature-register, core-mask, MMU-feature, coherency or timestamp query was executed. Do not infer these from the working GLES renderer or kernel release.
- Observed: local paths `~/.cache/s21plus-kbuild/Proton/include/uapi/drm/panfrost_drm.h`, `drivers/gpu/drm/panfrost/panfrost_drv.c`, `panfrost_gpu.c`, and `panfrost_device.h` were found. Their contents were not read in this run; no interface declarations from them are asserted.
- Hypothesis: before implementation, read the exact downstream header/driver and perform read-only DRM version/capability/GET_PARAM queries against the render node. A 5.4 release number alone is insufficient to determine the downstream uAPI.

## 3. Kernel configuration

- Source: inspected `kernels/r22/config-samsung-p3s.aarch64` using an anchored configuration-symbol search. This is the r22 repository config, not a verified byte-for-byte live config match.

| Label | Symbol | r22 source value |
|---|---|---|
| Source | `CONFIG_IKCONFIG` | `y` |
| Source | `CONFIG_IKCONFIG_PROC` | `y` |
| Source | `CONFIG_DRM` | `y` |
| Source | `CONFIG_DRM_PANFROST` | `m` |
| Source | `CONFIG_DRM_T2S_DECON` | `m` |
| Source | `CONFIG_DRM_GEM_SHMEM_HELPER` | `y` |
| Source | `CONFIG_DRM_GEM_CMA_HELPER` | `y` |
| Source | `CONFIG_DMA_SHARED_BUFFER` | `y` |
| Source | `CONFIG_SYNC_FILE` | `y` |
| Source | `CONFIG_UDMABUF` | `y` |
| Source | `CONFIG_DMABUF_TRACE` | `y` |
| Source | `CONFIG_DMABUF_SELFTESTS` | explicitly not set |
| Source | `CONFIG_SW_SYNC` | UNKNOWN; no matching line in the captured source search |
| Observed | Live `/proc/config.gz` | Guarded query was included in the second SSH batch, but its result was not retained in the truncated output; UNKNOWN |
| Observed | DRM syncobj support | UNKNOWN; neither a live capability query nor the downstream DRM driver feature flags were read |

- Hypothesis: dma-buf and sync-file configuration are useful prerequisites, but do not prove that all synchronization operations required by the chosen PanVK branch exist. Absence of a `CONFIG_SW_SYNC` line is not proof of absent DRM syncobj support.

## 4. Resources, toolchain and package repositories

| Label | Resource/tool | Captured value |
|---|---|---|
| Observed | Root and home storage | `/dev/loop0p2`: 102.8G total, 18.4G used, 79.1G available, 19% used |
| Observed | `/tmp` | tmpfs: 3.1G total, 72.0K used, 3.1G available |
| Observed | RAM | 7.0G total, 3.0G used, 228.7M free, 3.8G buff/cache, 2.9G available; 799.0M shared |
| Observed | Swap | 4.0G total, 317.0M used, 3.7G free |
| Observed | Compiler packages | `gcc-15.2.0-r9`, `libgcc-15.2.0-r9`, `libgcc-static-15.2.0-r9`, `musl-dev-1.2.6-r6` |
| Observed | LLVM package | `llvm23-libs-23.1.5-r0`; libraries do not establish an LLVM build toolchain |
| Observed | Existing commands | `/usr/sbin/gcc`, `/usr/sbin/cc`, `/usr/sbin/ld`, `/usr/sbin/pkg-config`, `/usr/sbin/python3` |
| Observed | Missing from PATH | `meson`, `ninja`, `g++`, `clang`, `llvm-config` |
| Observed | Python package | `python3-3.14.10-r1` |

- Observed repositories, from `/etc/apk/repositories`:
  - `http://mirror.postmarketos.org/postmarketos/main`
  - `http://cdn.alpinelinux.org/edge/main`
  - `http://cdn.alpinelinux.org/edge/community`
  - `http://cdn.alpinelinux.org/edge/testing`
- Observed: live kernel machine architecture is `aarch64`. A later `apk --print-arch` query was outside retained output, so its independent result is UNKNOWN.
- Observed: `apk search -v '*vulkan*'` and `apk policy` on this phone advertised the following packages from the configured local package index. Index freshness and current remote payload accessibility were not verified; no `apk update` or download was run.

| Label | Package | Available indexed version | Policy repository |
|---|---|---|---|
| Observed | `mesa-vulkan-panfrost` | `26.3.0-r0` | Alpine edge/main |
| Observed | `mesa-vulkan-layers` | `26.3.0-r0` | Alpine edge/main |
| Observed | `mesa-vulkan-swrast` | `26.3.0-r0` | Alpine edge/main |
| Observed | `vulkan-loader` | `1.4.360-r0` | installed and Alpine edge/main |
| Observed | `vulkan-tools` | `1.4.360-r0` | Alpine edge/main |
| Observed | `vulkan-headers`, `vulkan-loader-dev` | `1.4.360-r0` | search result only |
| Observed | `vulkan-validation-layers` | `1.4.360-r0` | search result only |

- Observed: other indexed Mesa Vulkan drivers included asahi, ati, broadcom, freedreno, imagination, intel, nouveau and virtio at `26.3.0-r0`. Availability is not evidence of relevance to Mali-G78.
- Hypothesis: disk capacity permits considering a native build, but the observed command set is incomplete for the archived Meson/Ninja build recipe. Peak build memory needs and all development dependencies remain UNKNOWN.

## 5. Existing G78 patcher and archived PanVK work

- Source: `pmaports/current/device-samsung-t2s/t2s-mesa-g78.py` patches only `/usr/lib/libgallium-*.so` and matching system/user Flatpak GL-extension libgallium files. Its comment explicitly says Vulkan/PanVK stays off. It does not select `libvulkan_panfrost.so`, other Vulkan driver libraries or ICD JSON files.
- Source: patcher replaces the second G57 model product ID `(9,0,3)` with G78 `(9,2,2)`, preserving G57 metadata, with 64-byte and 72-byte model-table layout recognition. This source inspection did not run the patcher.
- Source: archived directory `archive/not-working-2026-11-16/pmaports/current/t2s-vulkan` contains `README.md`, `APKBUILD`, `icd.json`, `t2s-vulkan`, `libvulkan_panfrost.so` and `panvk-v9-g78-full.patch.txt`.
- Observed: archived `.so` size is 18,982,688 bytes; patch size is 86,765 bytes. Neither ELF dependencies nor executable behavior were verified here.
- Source: archived recipe names package `t2s-vulkan`, version `26.3.0_git20261114-r0`, architecture `aarch64`, depending on `vulkan-loader`. It packages a prebuilt driver at `/usr/lib/t2s-vulkan/libvulkan_panfrost.so` and an opt-in ICD at `/usr/share/t2s-vulkan/icd.json`. These are recipe destinations, not observed installed phone files.
- Source: archived README describes Mesa base `github.com/funnymdzz/mesa`, commit `6598829019`, 26.3-devel, plus Lock283 panvk-g99-jm patches and t2s changes. This provenance is a document claim, not independently verified git history.
- Source: archived Meson recipe selects `-Dvulkan-drivers=panfrost`, empty Gallium drivers, Wayland/X11, `-Dpanfrost-kmds=panfrost,panthor`, mesa-clc, precomp compiler, LLVM/shared LLVM; disables GLX/EGL/GBM/OpenGL/GLES/tests. It builds `src/panfrost/vulkan/libvulkan_panfrost.so` in an Alpine edge aarch64 qemu-user chroot according to the README.
- Source: wrapper sets `VK_ICD_FILENAMES=/usr/share/t2s-vulkan/icd.json` and `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1` for its child. ICD declares file format `1.0.1`, library architecture `64`, API `1.4.354`. This declaration does not prove implementation completeness or conformance.
- Source: README explicitly calls this experimental and non-conformant. The archive directory name alone is not a runtime failure diagnosis.
- Source: captured patch excerpts add a G78 model and architecture-9 handling in PanVK physical-device/JM code, modify `panfrost_kmod.c` and `kbase_kmod.c`, and include extensive debug output. Excerpts also contain comments describing stubbed architecture-9 precompiled command paths. Exact completeness and correctness are UNKNOWN without full review and tests.
- Hypothesis: archived work is a concrete starting point for source review, but a Gallium model relabel alone is insufficient evidence for working PanVK. Review architecture-9 JM command generation and synchronization assumptions before reusing this prebuilt artifact.

## 6. Requested host cache tree state

| Label | Path | Observed state |
|---|---|---|
| Observed | `~/.cache/s21plus-kbuild/mesa-g78` | Directory contains only `libgallium-26.2.6.so` and `libgallium-26.2.6.so.orig`, each 38,134,544 bytes, dated Nov 13 |
| Observed | `~/.cache/s21plus-kbuild/mesa-src` | Contains `files/`, `mesa-26.2.6/` and `mesa-26.2.6.tar.xz` (68,703,420 bytes) |
| Observed | `~/.cache/s21plus-kbuild/mesa-src/files` | File listing exposed `src_panfrost_model_pan_model.c`, `src_panfrost_model_pan_model.h`, `src_panfrost_lib_kmod_panfrost_kmod.c`, `src_panfrost_lib_pan_props.c`, `src_panfrost_lib_pan_props.h` |
| Observed | Extracted source identity | Directory/archive filenames identify 26.2.6; `VERSION` contents and source hash were not read, so independently verified source version is UNKNOWN |
| Observed | PanVK configured/built | UNKNOWN: recursive file listing was bounded to its first 65 entries; Meson options, `meson-info`, build logs and Ninja targets were not inspected |
| Observed | Built Vulkan `.so` in these trees | UNKNOWN: no exhaustive artifact search completed; the only shared library artifact established in `mesa-g78` is libgallium |

- Source: the separately archived Vulkan recipe describes a 26.3-devel build. It must not be conflated with these 26.2.6-named cache directories.
- Hypothesis: obtain the missing build configuration and exact uAPI/capability evidence before choosing whether to rebuild the archived branch or adapt a current Mesa source tree. No implementation or install was performed by this research run.

## Failure and remaining evidence

- Observed failure: second SSH batch exited 1 after `ls -l /var/cache/apk /etc/apk/cache`. Output exceeded the return budget (38,955 original tokens); the preserved output does not establish the exact cause. Attempted action was read-only directory listing. Investigation stopped without retry.
- Observed limitation: earlier initial `find` deliberately suppressed missing-directory errors; its absence of matches does not establish exact directory existence.
- UNKNOWN before implementation: live DRM version, all Panfrost GET_PARAM values, syncobj/timeline capabilities, live config, exact ICD-directory existence, Flatpak/Android inventory, exhaustive cache-tree artifacts, Meson configuration, and archive ELF dependencies/correctness.
- Hypothesis: resume with narrowly bounded read-only queries after the failure has been acknowledged by the controlling agent/user; do not install or initialize a Vulkan driver as a substitute for missing diagnostics.
