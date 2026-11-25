SRC ?= $(HOME)/.cache/s21plus-kbuild/r23/Proton-a0d73239d600d9ec89e7ac4775d2139d4d61290e
export PATH := $(HOME)/.cache/s21plus-kbuild/camera-r22/bin:$(HOME)/.cache/s21plus-kbuild/bin:$(PATH)
export CCACHE_DISABLE := 1
unexport LDFLAGS
unexport LD_PRELOAD

modules clean:
	$(MAKE) -C $(SRC) O=out ARCH=arm64 CC=clang HOSTCC=gcc LD=ld.lld \
		CLANG_TRIPLE=aarch64-linux-gnu- CROSS_COMPILE=aarch64-alpine-linux-musl- \
		KBUILD_BUILD_VERSION=24-postmarketOS M=$(CURDIR) $@
