# Out-of-tree build against the prepared r22 tree (see VERIFY.md).
SRC ?= $(HOME)/.cache/s21plus-kbuild/mcd-shim/Proton-a0d73239d600d9ec89e7ac4775d2139d4d61290e
SYMVERS ?= $(HOME)/.cache/s21plus-kbuild/mcd-shim/r22-imports.symvers
export PATH := $(HOME)/.cache/s21plus-kbuild/camera-r22/bin:$(HOME)/.cache/s21plus-kbuild/bin:$(PATH)
export CCACHE_DISABLE := 1
unexport LDFLAGS

KMAKE = $(MAKE) -C $(SRC) O=out ARCH=arm64 CC=clang HOSTCC=gcc LD=ld.lld \
	CLANG_TRIPLE=aarch64-linux-gnu- CROSS_COMPILE=aarch64-alpine-linux-musl- \
	KBUILD_BUILD_VERSION=23-postmarketOS M=$(CURDIR) KBUILD_EXTRA_SYMBOLS=$(SYMVERS)

modules clean:
	$(KMAKE) $@
