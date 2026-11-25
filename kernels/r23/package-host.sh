#!/bin/sh
# Package the host build of build-host.sh as linux-samsung-p3s-5.4.302-r23.apk (same layout as the pmbootstrap r22 apk:
# boot/vmlinuz + stripped lib/modules) with abuild in the unprivileged aarch64 chroot of ops/gpu/vulkan (no sudo).
# Signed with that chroot's key: install on the phone with apk add --allow-untrusted. Output: kernels/r23/.
set -eu
K=$(cd "$(dirname "$0")" && pwd)
W=${W:-$HOME/.cache/s21plus-kbuild/r23}
B=$W/Proton-a0d73239d600d9ec89e7ac4775d2139d4d61290e
R=${VKBUILD:-$HOME/.cache/s21plus-vkbuild}
export PATH=$HOME/.cache/s21plus-kbuild/camera-r22/bin:$HOME/.cache/s21plus-kbuild/bin:$PATH
S=$W/stage; rm -rf "$S"; mkdir -p "$S/boot"
cd "$B"
make O=out ARCH=arm64 CC=clang HOSTCC=gcc NM=llvm-nm LD=ld.lld CLANG_TRIPLE=aarch64-linux-gnu- \
  CROSS_COMPILE=aarch64-alpine-linux-musl- INSTALL_MOD_PATH="$S" INSTALL_MOD_STRIP=1 modules_install > "$W/modules_install.log" 2>&1
rm -f "$S"/lib/modules/*/build "$S"/lib/modules/*/source
cp out/arch/arm64/boot/Image "$S/boot/vmlinuz"
mkdir -p "$S/usr/share/kernel/samsung-p3s"
cat out/include/config/kernel.release > "$S/usr/share/kernel/samsung-p3s/kernel.release"
A=$R/root/src/aport/linux-samsung-p3s; rm -rf "$A" "$R/root/src/apk"; mkdir -p "$A"
tar -C "$S" --owner=0 --group=0 --numeric-owner -czf "$A/kernel.tar.gz" boot lib usr
cat > "$A/APKBUILD" <<'EOF'
pkgname=linux-samsung-p3s
pkgver=5.4.302
pkgrel=23
pkgdesc="Samsung Galaxy S21 Ultra (p3s) downstream kernel"
arch="aarch64"
url="https://github.com/ProtonKernel/Proton"
license="GPL-2.0-only"
options="!strip !check !tracedeps"
source="kernel.tar.gz"
package() {
	mkdir -p "$pkgdir"
	cp -a "$srcdir/boot" "$srcdir/lib" "$srcdir/usr" "$pkgdir"/
}
EOF
"$R/ch.sh" "cd /src/aport/linux-samsung-p3s && abuild -F checksum && REPODEST=/src/apk abuild -F -d -P /src/apk > /src/abuild.log 2>&1 || { tail -20 /src/abuild.log; exit 1; }"
cp "$R"/root/src/apk/*/aarch64/linux-samsung-p3s-5.4.302-r23.apk "$K/"
sha256sum "$K/linux-samsung-p3s-5.4.302-r23.apk"
