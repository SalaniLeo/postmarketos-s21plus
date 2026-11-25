#!/bin/sh
# make-images.sh <kernel.apk> <base_vendor_boot.img> <outdir> [dtb]
# New boot.img from the apk's vmlinuz; vendor_boot = base ramdisk with only the modules it
# already contains replaced by the apk's copies (same paths). Nothing else changes.
set -eu
apk=$1; base=$2; out=$3; dtb=${4:-}
w=$(mktemp -d); trap 'rm -rf "$w"' EXIT
mkdir -p "$w/apk" "$w/rd" "$out"
tar --warning=no-unknown-keyword -xf "$apk" -C "$w/apk"
unpack_bootimg --boot_img "$base" --out "$w/vb" > "$w/info"
gzip -dc "$w/vb/vendor_ramdisk" | (cd "$w/rd" && cpio -idm --quiet)
rel=$(basename "$w/apk/lib/modules/"*)
n=0
for f in $(cd "$w/rd/usr/lib/modules/$rel" && find . -name '*.ko'); do
	cp "$w/apk/lib/modules/$rel/$f" "$w/rd/usr/lib/modules/$rel/$f"; n=$((n+1))
done
depmod -b "$w/rd/usr" "$rel" 2>/dev/null || true
(cd "$w/rd" && find . | LC_ALL=C sort | cpio -o -H newc -R 0:0 --quiet | gzip -9) > "$w/rd.gz"
cmd=$(sed -n 's/^vendor command line args: //p' "$w/info")
mkbootimg --header_version 3 --kernel "$w/apk/boot/vmlinuz" -o "$out/boot.img"
mkbootimg --header_version 3 --pagesize 0x800 --dtb "${dtb:-$w/vb/dtb}" --vendor_ramdisk "$w/rd.gz" \
	--vendor_cmdline "$cmd" --vendor_boot "$out/vendor_boot.img"
echo "replaced $n modules"; sha256sum "$out/boot.img" "$out/vendor_boot.img"
