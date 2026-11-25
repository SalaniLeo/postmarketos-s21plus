#!/bin/sh
# Create the unprivileged aarch64 Alpine edge build chroot used for PanVK. Needs a qemu-aarch64 binfmt handler
# registered as /usr/bin/qemu-aarch64-static (Arch: qemu-user-static + qemu-user-static-binfmt); the binary is copied
# into the chroot. Downloads: Alpine minirootfs + packages, Mesa git + the funnymdzz fork commit.
# Recreates what ~/.cache/s21plus-vkbuild held on 2026-11-17; existing chroots are left alone.
set -e
R=${VKBUILD:-$HOME/.cache/s21plus-vkbuild}
[ -d "$R/root/usr" ] && { echo "chroot exists: $R/root"; exit 0; }
mkdir -p "$R/root"
cd "$R"
[ -f alpine-minirootfs-aarch64.tar.gz ] || curl -fLo alpine-minirootfs-aarch64.tar.gz \
  https://dl-cdn.alpinelinux.org/alpine/edge/releases/aarch64/alpine-minirootfs-20260805-aarch64.tar.gz
tar -xzf alpine-minirootfs-aarch64.tar.gz -C root
cp "${QEMU_STATIC:-/usr/bin/qemu-aarch64-static}" root/usr/bin/qemu-aarch64-static
cp /etc/resolv.conf root/etc/
cat > ch.sh <<'EOS'
#!/bin/sh
# Enter the aarch64 Alpine build chroot (unprivileged). Without a host qemu-aarch64 binfmt handler, register one in
# a private binfmt_misc instance of a new user+mount namespace (Linux 6.7+), using the chroot's own qemu copy.
R=$HOME/.cache/s21plus-vkbuild/root
E="/usr/bin/env -i PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin HOME=/root TERM=dumb /bin/sh -c"
if [ -e /proc/sys/fs/binfmt_misc/qemu-aarch64 ]; then exec unshare -r chroot $R $E "$*"; fi
M='\x7fELF\x02\x01\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x02\x00\xb7\x00'
K='\xff\xff\xff\xff\xff\xff\xff\x00\xff\xff\xff\xff\xff\xff\xff\xff\xfe\xff\xff\xff'
export R E M K C="$*"
exec unshare -rm sh -c 'mount -t binfmt_misc binfmt_misc /proc/sys/fs/binfmt_misc &&
  echo ":qemu-aarch64:M::$M:$K:$R/usr/bin/qemu-aarch64-static:F" > /proc/sys/fs/binfmt_misc/register &&
  exec chroot $R $E "$C"'
EOS
chmod +x ch.sh
./ch.sh 'apk add bison build-base clang23-dev cmake elfutils-dev expat-dev flex git glslang libclc-dev libdrm-dev \
  libx11-dev libxcb-dev libxext-dev libxfixes-dev libxrandr-dev libxshmfence-dev libxxf86vm-dev llvm23-dev meson \
  musl-utils pkgconf py3-mako py3-packaging py3-ply py3-yaml python3 spirv-llvm-translator-dev spirv-tools-dev \
  vulkan-loader-dev vulkan-tools wayland-dev wayland-protocols zlib-dev zstd-dev'
./ch.sh 'mkdir -p /src && cd /src && git clone https://gitlab.freedesktop.org/mesa/mesa.git && cd mesa &&
  git fetch https://github.com/funnymdzz/mesa.git 6598829019c0746aa8e473b4ae1c980cbfa6ea4b && git checkout 6598829019c0746aa8e473b4ae1c980cbfa6ea4b'
