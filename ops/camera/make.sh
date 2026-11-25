#!/bin/sh
set -eu
export PATH=$HOME/.cache/s21plus-kbuild/camera-r22/bin:$HOME/.cache/s21plus-kbuild/bin:$PATH
export CCACHE_DISABLE=1
unset LDFLAGS
cd $HOME/.cache/s21plus-kbuild/camera-r22/Proton-a0d73239d600d9ec89e7ac4775d2139d4d61290e
exec make O=out ARCH=arm64 LLVM=1 CC=clang HOSTCC=gcc HOSTLDLIBS_extract-cert=-l:libcrypto.so.3 LD=ld.lld CLANG_TRIPLE=aarch64-linux-gnu- CROSS_COMPILE=aarch64-alpine-linux-musl- KBUILD_BUILD_VERSION=23-postmarketOS "$@"
