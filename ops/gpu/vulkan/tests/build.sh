#!/bin/sh
# Build t2svk-test and t2svk-wsi for the phone inside the aarch64 Alpine chroot
# (gcc, vulkan-headers, vulkan-loader-dev, wayland-dev, wayland-protocols).
set -e
R=${VKBUILD:-$HOME/.cache/s21plus-vkbuild}/root
D=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$R/src/t2svk"
cp -r "$D/t2svk-test.c" "$D/t2svk-wsi.c" "$D/shaders" "$R/src/t2svk/"
unshare -r chroot "$R" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin /bin/sh -c '
  cd /src/t2svk && gcc -O2 -Wall -o t2svk-test t2svk-test.c -lvulkan &&
  X=/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml &&
  wayland-scanner client-header $X xdg-shell-client-protocol.h &&
  wayland-scanner private-code $X xdg-shell-protocol.c &&
  gcc -O2 -Wall -I. -o t2svk-wsi t2svk-wsi.c xdg-shell-protocol.c -lvulkan -lwayland-client'
cp "$R/src/t2svk/t2svk-test" "$D/t2svk-test.aarch64"
cp "$R/src/t2svk/t2svk-wsi" "$D/t2svk-wsi.aarch64"
