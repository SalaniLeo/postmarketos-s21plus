#!/bin/sh
# Install the opt-in PanVK build on the phone (run on the laptop). Files touched on the phone:
#   /usr/lib/t2s-vulkan/libvulkan_panfrost.so  /usr/share/t2s-vulkan/icd.json  /usr/bin/t2s-vulkan
# No file in /usr/share/vulkan/icd.d or /etc/vulkan is created, so no app uses it unless started via t2s-vulkan.
# Rollback: ./uninstall-phone.sh
# Superseded by the t2s-vulkan apk (install-apk.sh); do not mix: apk owns these paths after install-apk.sh.
set -e
D=$(cd "$(dirname "$0")" && pwd)
SO=${1:-$D/libvulkan_panfrost.so}
[ -f "$SO" ] || { echo "missing $SO (build first: ../scripts/build.sh)" >&2; exit 1; }
P=user@172.16.42.1
ssh $P 'mkdir -p /tmp/t2s-vulkan-inst'
ssh $P 'cat > /tmp/t2s-vulkan-inst/libvulkan_panfrost.so' < "$SO"
ssh $P 'cat > /tmp/t2s-vulkan-inst/icd.json' < "$D/icd.json"
ssh $P 'cat > /tmp/t2s-vulkan-inst/t2s-vulkan' < "$D/t2s-vulkan"
ssh $P 'cd /tmp/t2s-vulkan-inst && sudo install -Dm755 libvulkan_panfrost.so /usr/lib/t2s-vulkan/libvulkan_panfrost.so &&
  sudo install -Dm644 icd.json /usr/share/t2s-vulkan/icd.json && sudo install -Dm755 t2s-vulkan /usr/bin/t2s-vulkan &&
  rm -rf /tmp/t2s-vulkan-inst && sync && sha256sum /usr/lib/t2s-vulkan/libvulkan_panfrost.so && t2s-vulkan vulkaninfo --summary 2>/dev/null | grep -E "deviceName|driverInfo|apiVersion"'
