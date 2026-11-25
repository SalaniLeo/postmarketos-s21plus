#!/bin/sh
# Apply the patch series to the Mesa fork in the chroot (if not applied yet), build libvulkan_panfrost.so and
# copy the stripped driver to ../pkg/.
# RELEASE=1: release build (-O3, NDEBUG, -g + frame pointers for perf, stripped for install; Mesa refuses LTO) in build-rel
# -> pkg/libvulkan_panfrost.so (the packaged default); default: debugoptimized (assertions) in build
# -> pkg/libvulkan_panfrost-debug.so (t2s-vulkan-debug).
set -e
R=${VKBUILD:-$HOME/.cache/s21plus-vkbuild}
D=$(cd "$(dirname "$0")/.." && pwd)
M=$R/root/src/mesa
if ! git -C "$M" log --oneline -1 --grep='panvk: v9 JM baseline' | grep -q .; then
  git -C "$M" checkout -q -b t2s-v9 6598829019c0746aa8e473b4ae1c980cbfa6ea4b
  git -C "$M" -c user.name=t2s -c user.email=t2s@invalid am -q "$D"/patches/*.patch
fi
B=build; O=-Dbuildtype=debugoptimized; OUT=libvulkan_panfrost-debug.so
[ "$RELEASE" = 1 ] && OUT=libvulkan_panfrost.so B=build-rel O='-Dbuildtype=release -Db_ndebug=true -Ddebug=true -Dc_args=-fno-omit-frame-pointer -Dcpp_args=-fno-omit-frame-pointer'
if [ ! -f "$M/$B/build.ninja" ]; then
  "$R/ch.sh" "cd /src/mesa && meson setup $B $O -Dvulkan-drivers=panfrost \\
    -Dgallium-drivers= -Dplatforms=wayland,x11 -Dpanfrost-kmds=panfrost,panthor -Dmesa-clc=enabled \
    -Dprecomp-compiler=enabled -Dllvm=enabled -Dshared-llvm=enabled -Dglx=disabled -Degl=disabled -Dgbm=disabled \
    -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Dtools= -Dvideo-codecs= -Dbuild-tests=false -Dvulkan-layers="
fi
"$R/ch.sh" "cd /src/mesa && ninja -C $B src/panfrost/vulkan/libvulkan_panfrost.so > /src/build.log 2>&1 || { grep -E 'error' /src/build.log | head; exit 1; }; strip -o /src/libvulkan_panfrost.so $B/src/panfrost/vulkan/libvulkan_panfrost.so"
cp "$R/root/src/libvulkan_panfrost.so" "$D/pkg/$OUT"
sha256sum "$D/pkg/$OUT"
