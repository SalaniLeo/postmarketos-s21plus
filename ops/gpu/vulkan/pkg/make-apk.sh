#!/bin/sh
# Build the t2s-vulkan apks (pmaports/current/t2s-vulkan) from pkg/libvulkan_panfrost.so (RELEASE=1 scripts/build.sh)
# and pkg/libvulkan_panfrost-debug.so (scripts/build.sh), copied into the aport, with abuild in the unprivileged aarch64 build chroot
# (no sudo; signed with the chroot's own abuild key, so the phone installs them with --allow-untrusted).
# Updates the sha512sums in the repo APKBUILD and copies the apks to pkg/apk/. Install: pkg/install-apk.sh
# (pmbootstrap build works too: copy the aport + both .so files to <aports>/temp/t2s-vulkan.)
set -e
R=${VKBUILD:-$HOME/.cache/s21plus-vkbuild}
D=$(cd "$(dirname "$0")" && pwd)
A=$(cd "$D/../../../../pmaports/current/t2s-vulkan" && pwd)
B=$R/root/src/aport/t2s-vulkan
for f in libvulkan_panfrost.so libvulkan_panfrost-debug.so; do
  [ -f "$D/$f" ] || { echo "missing $D/$f (build first)" >&2; exit 1; }
done
cp "$D"/libvulkan_panfrost.so "$D"/libvulkan_panfrost-debug.so "$A"/
rm -rf "$B" "$R/root/src/apk"; mkdir -p "$B"
cp "$A"/APKBUILD "$A"/icd.json "$A"/icd-debug.json "$A"/t2s-vulkan "$A"/t2s-vulkan-icd.post-install "$A"/t2s-vulkan-icd.post-upgrade "$A"/t2s-vulkan-icd.pre-deinstall "$A"/libvulkan_panfrost.so \
  "$A"/libvulkan_panfrost-debug.so "$B"/
"$R/ch.sh" "cd /src/aport/t2s-vulkan && abuild -F checksum && REPODEST=/src/apk abuild -F -d -P /src/apk > /src/abuild.log 2>&1 || { tail -20 /src/abuild.log; exit 1; }"
cp "$B"/APKBUILD "$A"/APKBUILD
mkdir -p "$D"/apk
cp "$R"/root/src/apk/*/aarch64/t2s-vulkan*.apk "$D"/apk/
ls -la "$D"/apk; sha256sum "$D"/apk/*.apk
