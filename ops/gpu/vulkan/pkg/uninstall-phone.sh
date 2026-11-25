#!/bin/sh
# Remove everything install-phone.sh put on the phone (vulkan-tools stays; remove it with: sudo apk del vulkan-tools).
ssh user@172.16.42.1 'sudo rm -f /usr/lib/t2s-vulkan/libvulkan_panfrost.so /usr/share/t2s-vulkan/icd.json /usr/bin/t2s-vulkan &&
  sudo rmdir /usr/lib/t2s-vulkan /usr/share/t2s-vulkan 2>/dev/null; sync; ls /usr/lib/t2s-vulkan /usr/share/t2s-vulkan 2>&1 | head -2'
