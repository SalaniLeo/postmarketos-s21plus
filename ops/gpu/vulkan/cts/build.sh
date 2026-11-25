#!/bin/sh
# Cross-build deqp-vk (VK-GL-CTS vulkan-cts-1.4.7.1) for the phone (aarch64 musl) on the host with clang,
# using the Alpine build chroot of scripts/setup-chroot.sh as sysroot. Output: $C/build/external/vulkancts/modules/vulkan/deqp-vk
set -e
C=${CTS:-$HOME/.cache/s21plus-cts}
D=$(cd "$(dirname "$0")" && pwd)
if [ ! -d "$C/src" ]; then
  git clone -q --depth 1 -b vulkan-cts-1.4.7.1 https://github.com/KhronosGroup/VK-GL-CTS.git "$C/src"
  (cd "$C/src" && python3 external/fetch_sources.py)
fi
cmake -S "$C/src" -B "$C/build" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$D/toolchain-aarch64-musl.cmake" \
  -DCMAKE_BUILD_TYPE=Release -DDEQP_TARGET=wayland -DSELECTED_BUILD_TARGETS=deqp-vk -DWAYLAND_SCANNER=/usr/bin/wayland-scanner
ninja -C "$C/build" deqp-vk
