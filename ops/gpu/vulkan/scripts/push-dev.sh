#!/bin/sh
# Push the chroot build to a tmpfs test prefix on the phone (DEST, default /tmp/vk/dev; no system files touched).
# Debug info is stripped, symbols are kept for perf and uprobes. RELEASE=1 pushes build-rel instead of build.
set -e
R=${VKBUILD:-$HOME/.cache/s21plus-vkbuild}
D=${DEST:-/tmp/vk/dev}
B=build; [ "$RELEASE" = 1 ] && B=build-rel
"$R/ch.sh" "strip --strip-debug -o /src/libvulkan_panfrost.so /src/mesa/$B/src/panfrost/vulkan/libvulkan_panfrost.so"
sha256sum "$R/root/src/libvulkan_panfrost.so"
ssh user@172.16.42.1 "mkdir -p $D && cat > $D/libvulkan_panfrost.so.new && mv $D/libvulkan_panfrost.so.new $D/libvulkan_panfrost.so &&
printf '{\"file_format_version\":\"1.0.1\",\"ICD\":{\"library_path\":\"$D/libvulkan_panfrost.so\",\"api_version\":\"1.3.354\",\"library_arch\":\"64\"}}\n' > $D/icd.json && cat $D/icd.json && sha256sum $D/libvulkan_panfrost.so" < "$R/root/src/libvulkan_panfrost.so"
