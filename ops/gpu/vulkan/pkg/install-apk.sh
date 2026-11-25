#!/bin/sh
# Install the t2s-vulkan apks from pkg/apk on the phone (run on the laptop). Replaces the files of install-phone.sh.
# Default: t2s-vulkan t2s-vulkan-icd t2s-vulkan-debug. ICD=0: without t2s-vulkan-icd (opt-in only, t2s-vulkan wrapper).
# Rollback: ssh user@172.16.42.1 sudo apk del t2s-vulkan-icd                          (no system ICD, GTK default untouched)
#           ssh user@172.16.42.1 sudo apk del t2s-vulkan t2s-vulkan-icd t2s-vulkan-debug (everything)
# A running GNOME session picks up the GSK_RENDERER default of t2s-vulkan-icd only after the next login.
set -e
D=$(cd "$(dirname "$0")" && pwd)
P=user@172.16.42.1
. "$D/../../../../pmaports/current/t2s-vulkan/APKBUILD"
V=$pkgver-r$pkgrel
N="t2s-vulkan t2s-vulkan-debug"; [ "$ICD" = 0 ] || N="$N t2s-vulkan-icd"
ssh $P 'rm -rf /tmp/t2s-vulkan-apk && mkdir -p /tmp/t2s-vulkan-apk'
for n in $N; do ssh $P "cat > /tmp/t2s-vulkan-apk/$n-$V.apk" < "$D/apk/$n-$V.apk"; done
ssh $P "cd /tmp/t2s-vulkan-apk && sudo apk add --allow-untrusted ./*.apk && rm -rf /tmp/t2s-vulkan-apk && sync &&
  apk list -I 2>/dev/null | grep t2s-vulkan && sha256sum /usr/lib/t2s-vulkan/libvulkan_panfrost.so &&
  vulkaninfo --summary 2>/dev/null | grep -E 'deviceName|driverInfo|apiVersion'"
