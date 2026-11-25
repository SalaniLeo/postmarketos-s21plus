# Camera modules for r22: blocked by incompatible config constraints

No camera .ko files were produced. No loadability or CRC compatibility claim is made.
`modules-r22/load-order.txt` remains empty. No phone access, flashing, pmbootstrap
operations, or modifications to kernels/, images/, or pmaports/ were performed.

## Proven config problem

The file named `config-r22.actual` is extracted from the r22 package image, but it
is NOT the config used to build that image. The source deliberately embeds a fixed
vendor defconfig. In the freshly extracted, ordered-patched source, kernel/Makefile
contains:

```make
$(obj)/config_data: arch/arm64/configs/exynos2100-r9sxxx_defconfig FORCE
	$(call filechk,cat)
```

The extracted config is byte-for-byte identical to that vendor defconfig. Its
header says 5.4.290 / Android clang 20. The package image's Linux banner instead
says 5.4.302-ProtonPlus-v6.1.0 / Alpine clang 23.1.5 / #23-postmarketOS.
The embedded config and kernels/r22/config-samsung-p3s.aarch64 differ in 241
CONFIG entries, including CONFIG_LOCALVERSION (empty vs -ProtonPlus-v6.1.0).
All differences are recorded in `config-source-differences.json`.

Running the requested clang olddefconfig against the extracted config removes
`CONFIG_UNINLINE_SPIN_UNLOCK=y` and introduces 66 new =y entries. No definition
for UNINLINE_SPIN_UNLOCK exists in the current source's Kconfig files; it appears
only in stale defconfigs. `config-validation.json` records the exact changes.
This conflicts with the explicit requirement to preserve every =y option and only
enable camera requirements as modules. No production compilation was attempted
with that altered config. The scratch out/.config is diagnostic, not approved.

This attempt stops because satisfying both the specified config restrictions and
APKBUILD's required olddefconfig is impossible with this input. Using the recipe
config as the build baseline requires a revised task constraint. Its identity
would still need the requested rebuilt-vmlinux CRC cross-check; no assumption of
ABI identity is warranted from the recipe alone.

## Preparation fixes and reproducible commands

Inputs and existing extraction prerequisites are recorded in the previous attempt's
logs and the scripts. Scratch root:
`~/.cache/s21plus-kbuild/camera-r22`.
Source commit: `a0d73239d600d9ec89e7ac4775d2139d4d61290e`.

From `<repo>`:

```sh
set -eu
python ops/camera/prepare.py > ops/camera/prepare.log 2>&1
sh ops/camera/make.sh olddefconfig > ops/camera/prepare-build.log 2>&1
python ops/camera/check-config.py
# The preceding command exits 1: CONFIG_UNINLINE_SPIN_UNLOCK was removed.
```

`prepare.py` discards only the task-specific scratch source and re-extracts the
archive. It parses the source= list in kernels/r22/APKBUILD and applies all 16
patches in exactly that order. All patches succeeded. It applies the compiler_types.h
and Mali Kbuild substitutions, disables Makefiles only under sensorhub, vision,
and panel/ea8082, and retains all camera Makefiles. It implements the persistent
parts of downstreamkernel_prepare: copies devicepkg-dev's compiler-gcc.h and
removes -Werror forms from Makefile, Makefile.common, and Kbuild files. The transient
gcc oldconfig pass is omitted: the APKBUILD immediately overwrites its result before
clang olddefconfig, which is the effective configuration pass used here.

`make.sh` uses ARCH=arm64, LLVM=1, CC=clang, HOSTCC=gcc, LD=ld.lld,
CLANG_TRIPLE=aarch64-linux-gnu-, CROSS_COMPILE=aarch64-alpine-linux-musl-,
KBUILD_BUILD_VERSION=23-postmarketOS, CCACHE_DISABLE=1, and unsets LDFLAGS.
Host clang and lld report 23.1.5, matching the r22 log's package version.

Two host preparation failures were diagnosed and fixed:

- The inherited LD_PRELOAD injected the glibc libchromaleon library into musl
  cross-binutils. Each cross-tool wrapper now unsets LD_PRELOAD.
- Host OpenSSL 4 lacks the ENGINE API used by scripts/extract-cert. Linking that
  host utility with HOSTLDLIBS_extract-cert=-l:libcrypto.so.3 uses the installed
  OpenSSL 3 compatibility library. No target source changes were needed.

A diagnostic modules_prepare invocation completed successfully (exit 0) with the
changed config after the host fixes; see prepare-build.log. It is not evidence of an acceptable production config.

## Verification

| Check | Result |
|---|---|
| Ordered patches | 16 applied successfully |
| Embedded config equals fixed vendor defconfig | Yes, byte-for-byte |
| Base =y options preserved by olddefconfig | No: CONFIG_UNINLINE_SPIN_UNLOCK removed |
| Camera modules produced | 0 |
| Per-module vermagic | Not run: no produced modules |
| Rebuilt-vmlinux CRC cross-check | Not run: no vmlinux built; 0 symbols checked |
| Per-module __versions CRC audit | Not run: no produced modules |
| Exact unresolved symbols | Unknown: no modpost reached |
| Compile flags consistent with reference | Unknown: no produced modules |

Reference module inspected:
`reference/lib/modules/5.4.302-ProtonPlus-v6.1.0/kernel/block/blk-sec-stats.ko`
under the scratch root. Its vermagic is
`5.4.302-ProtonPlus-v6.1.0 SMP preempt mod_unload modversions aarch64`.
It contains neither .text.__cfi_check nor __patchable_function_entries.
These section observations alone do not establish SCS/LTO equivalence.
The recovered reference/vmlinux from the previous attempt remains unvalidated and
was not used as a CRC authority. No zero-mismatch or zero-unresolved result is claimed.
