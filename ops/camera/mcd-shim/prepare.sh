#!/bin/sh
# Replicates kernels/r22/APKBUILD prepare() (persistent parts) in a scratch tree.
set -eu
R=$(cd "$(dirname "$0")/../../.." && pwd)
W=$HOME/.cache/s21plus-kbuild/mcd-shim
S=$W/Proton-a0d73239d600d9ec89e7ac4775d2139d4d61290e
rm -rf "$S"
tar -xf $HOME/.cache/s21plus-kbuild/proton/proton.tar.gz -C "$W"
cd "$S"
for p in $(sed -n '/^source="/,/^"/p' $R/kernels/r22/APKBUILD | grep -E '^\s*[^ ]+\.patch\s*$'); do
	echo "patch $p"
	patch -p1 --forward -s -i "$R/kernels/r22/patches/$p"
done
sed -i 's|#include <linux/compiler-gcc.h>|/* patched out compiler-gcc.h */|' include/linux/compiler_types.h
find drivers/sensorhub drivers/vision drivers/video/fbdev/exynos/panel/ea8082 \
	drivers/media/platform/exynos/camera \
	-name Makefile -exec sh -c 'echo "# disabled for pmOS" > "$1"' _ {} \;
sed -i 's|backend/gpu/mali_kbase_pm_adaptive.c|backend/gpu/mali_kbase_pm_adaptive.o|' drivers/gpu/arm/bv_r38p0/backend/gpu/Kbuild
# downstreamkernel_prepare persistent parts: devicepkg-dev compiler-gcc.h, strip -Werror
tar -xOf $(ls $HOME/.local/var/pmbootstrap/cache_apk_x86_64/devicepkg-dev-*.apk | head -1) usr/share/devicepkg-dev/compiler-gcc.h > include/linux/compiler-gcc.h
find . -type f \( -name Makefile -o -name Makefile.common -o -name Kbuild \) -exec sed -i -e 's/-Werror-/-W/g' -e 's/-Werror=/-W/g' -e 's/-Werror//g' {} +
mkdir -p out
cp $R/kernels/r22/config-samsung-p3s.aarch64 out/.config
