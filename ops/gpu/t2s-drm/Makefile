# Out-of-tree build of t2s_drm.ko against the prepared r22 tree (ops/camera/mcd-shim/VERIFY.md).
SRC ?= $(HOME)/.cache/s21plus-kbuild/mcd-shim/Proton-a0d73239d600d9ec89e7ac4775d2139d4d61290e
SYMVERS ?= $(CURDIR)/r22-t2s-drm.symvers
export PATH := $(HOME)/.cache/s21plus-kbuild/camera-r22/bin:$(HOME)/.cache/s21plus-kbuild/bin:$(PATH)
export CCACHE_DISABLE := 1
unexport LDFLAGS
unexport LD_PRELOAD

KMAKE = $(MAKE) -C $(SRC) O=out ARCH=arm64 CC=clang HOSTCC=gcc LD=ld.lld \
	CLANG_TRIPLE=aarch64-linux-gnu- CROSS_COMPILE=aarch64-alpine-linux-musl- \
	KBUILD_BUILD_VERSION=23-postmarketOS M=$(CURDIR) KBUILD_EXTRA_SYMBOLS=$(SYMVERS)

modules:
	$(KMAKE) modules
	aarch64-alpine-linux-musl-strip --strip-debug t2s_drm.ko

clean:
	$(KMAKE) clean
