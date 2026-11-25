#!/bin/sh
# Host build of r24 without pmbootstrap/sudo: same tarball, patches (APKBUILD order), config and make flags as
# APKBUILD prepare()/build(); binutils from the pmbootstrap native chroot (camera-r22/bin wrappers).
# NM=llvm-nm: the wrapped GNU nm cannot read LTO bitcode, so the TRIM_UNUSED_KSYMS module symbol lists came out empty.
# Output tree: $W/Proton-<commit>/out. Usage: build-host.sh prepare|build|all
set -eu
K=$(cd "$(dirname "$0")" && pwd)
W=${W:-$HOME/.cache/s21plus-kbuild/r24}
C=a0d73239d600d9ec89e7ac4775d2139d4d61290e
TAR=$HOME/.local/var/pmbootstrap/cache_distfiles/linux-samsung-p3s-$C.tar.gz
GCCH=$HOME/.local/var/pmbootstrap/cache_git/pmaports/main/devicepkg-dev/compiler-gcc.h
B=$W/Proton-$C
export PATH=$HOME/.cache/s21plus-kbuild/camera-r22/bin:$HOME/.cache/s21plus-kbuild/bin:$PATH
export CCACHE_DISABLE=1
unset LDFLAGS
mk() { make O=out ARCH=arm64 CC=clang HOSTCC=gcc NM=llvm-nm HOSTLDLIBS_extract-cert=-l:libcrypto.so.3 LD=ld.lld \
  CLANG_TRIPLE=aarch64-linux-gnu- CROSS_COMPILE=aarch64-alpine-linux-musl- "$@"; }

prepare() {
  rm -rf "$B"; mkdir -p "$W"; tar -xzf "$TAR" -C "$W"; cd "$B"
  for p in $(sed -n '/^source="/,/^"/p' "$K/APKBUILD" | grep '\.patch$'); do
    patch -p1 -N --no-backup-if-mismatch < "$K/patches/$p" > /dev/null || { echo "patch failed: $p"; exit 1; }
    echo "applied $p"
  done
  sed -i 's|#include <linux/compiler-gcc.h>|/* patched out compiler-gcc.h */|' include/linux/compiler_types.h
  find drivers/sensorhub drivers/vision drivers/video/fbdev/exynos/panel/ea8082 drivers/media/platform/exynos/camera \
    -name Makefile -exec sh -c 'echo "# disabled for pmOS" > "$1"' _ {} \;
  sed -i 's|backend/gpu/mali_kbase_pm_adaptive.c|backend/gpu/mali_kbase_pm_adaptive.o|' \
    drivers/gpu/arm/bv_r38p0/backend/gpu/Kbuild
  # downstreamkernel_prepare
  cp "$GCCH" include/linux/compiler-gcc.h
  find . -type f \( -name Makefile -o -name Makefile.common -o -name Kbuild \) -exec \
    sed -i -e 's/-Werror-/-W/g' -e 's/-Werror=/-W/g' -e 's/-Werror//g' {} +
  mkdir -p out; cp "$K/config-samsung-p3s.aarch64" out/.config
  mk olddefconfig > out/olddefconfig.log 2>&1
  grep -E "^CONFIG_(CC_IS_CLANG|LTO_CLANG|THINLTO|SHADOW_CALL_STACK|DRM_SCHED|DRM_PANFROST)=" out/.config
}

build() {
  cd "$B"
  mk -j"${JOBS:-14}" KBUILD_BUILD_VERSION=25-postmarketOS Image modules > out/build.log 2>&1 || {
    grep -E 'error:|Error [0-9]' out/build.log | head; exit 1; }
  ls -la out/arch/arm64/boot/Image; cat out/include/config/kernel.release
}

case "${1:-all}" in
prepare) prepare ;;
build) build ;;
all) prepare; build ;;
esac
