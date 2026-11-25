#!/bin/bash
# Host-side mirror of linux-samsung-t2s APKBUILD prepare()/build(), for fast
# iteration without pmbootstrap/sudo. Usage: hostkbuild.sh prepare|build [make args]
set -e
SRC=~/.cache/s21plus-kbuild/flop_exynos2100_kernel-3c8fa1191537d5b1857fefaea38fc0e264a392f3
OUT="$SRC/out"
FRAG=${FRAG:-~/.local/var/pmbootstrap/cache_git/pmaports/device/testing/linux-samsung-t2s/pmos.config}
export PLATFORM_VERSION=11 ANDROID_MAJOR_VERSION=r SEC_BUILD_CONF_VENDOR_BUILD_OS=13
JOBS=${JOBS:-8}
cd "$SRC"
export PATH="$HOME/.cache/s21plus-kbuild/bin:$PATH"
mk() { make O="$OUT" ARCH=arm64 LLVM=1 LLVM_IAS=1 CROSS_COMPILE=aarch64-linux-gnu- "$@"; }

case "$1" in
prepare)
	if [ ! -e .werror-stripped ]; then
		find . -path ./out -prune -o -type f \( -name Makefile -o -name Kbuild \) -exec \
			sed -i -e 's/-Werror=/-W/g' -e 's/-Werror-/-W/g' -e 's/-Werror//g' {} +
		touch .werror-stripped
	fi
	mk exynos2100-unified_defconfig
	ARCH=arm64 scripts/kconfig/merge_config.sh -m -O "$OUT" "$OUT"/.config "$FRAG"
	mk olddefconfig
	;;
build)
	shift
	[ $# -gt 0 ] || set -- Image modules dtbs
	mk -j"$JOBS" -k "$@" 2>&1 | tee "$OUT"/build.log | grep -E --line-buffered 'error:|Error [0-9]|^make.*\*\*\*' || true
	echo "exit: ${PIPESTATUS[0]}"
	;;
esac
