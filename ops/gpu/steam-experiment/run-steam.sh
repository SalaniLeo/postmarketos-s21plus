#!/bin/sh
# Inside the chroot as user: start the native arm64 Steam client (it updates itself on first start).
S=$HOME/.local/share/Steam
mkdir -p "$HOME/.steam"
ln -sfn "$S" "$HOME/.steam/root"; ln -sfn "$S" "$HOME/.steam/steam"
ln -sfn "$S/linuxarm64" "$HOME/.steam/sdkarm64"
ln -sfn "$S/ubuntu12_32" "$HOME/.steam/bin32"; ln -sfn "$S/ubuntu12_64" "$HOME/.steam/bin64"
cd "$S"
export LD_LIBRARY_PATH="$S/steamrtarm64:${LD_LIBRARY_PATH-}"
exec "$S/steamrtarm64/steam" "$@"
