
#!/bin/bash
# Deploy the haptics feature. Usage: deploy.sh [stage1|enable]   (default stage1)
#   stage1: download+verify firmware on the laptop, push firmware + shim source + udev rule + service (service NOT enabled).
#           Nothing touches the haptic driver until the next boot (the driver loads /lib/firmware at probe).
#   enable: after a reboot with the firmware in place, check dmesg for "Firmware revision" and enable+start the service.
set -eu
here=$(cd "$(dirname "$0")" && pwd); . "$here/../_lib/t2s-deploy.sh"
FEAT=haptics-vibra
BASE=https://raw.githubusercontent.com/Exynos-2100/android_vendor_samsung_p3s/469905d3b76fdfd90cc9f4d5ca2cfc7138421e65/proprietary/vendor/firmware
# file  git-blob-sha1 (from the GitHub tree API, 2026-11-14)
FW="cs40l25a.wmfw 58ace035001c080200142b31c15a51776c6cb59b
cs40l20.bin 37f8df394f1339ab6490865d9d787898ad1d2971
cs40l25a_exc.bin 7c0bc27364c7d586e00f0a7aa8621e2b63e9fe3b
cs40l25a_f0.bin 31a3cf31c6993ec226e0048b2e6d770a9c8aefb9"
cmd=${1:-stage1}
t2s_guard
case $cmd in
stage1)
    t2s_confirm "download 4 firmware files (about 47 KB, from $BASE), build t2s-vibrad on the phone, install udev rule + OpenRC service (not enabled)"
    tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
    echo "$FW" | while read -r f sha; do
        curl -fsSL "$BASE/$f" -o "$tmp/$f"
        got=$(git hash-object "$tmp/$f")
        case $got in "$sha"*) echo "  ok $f" ;; *) echo "BAD blob hash for $f: $got (expected $sha*)" >&2; exit 1 ;; esac
    done
    echo "$FW" | while read -r f _; do t2s_push $FEAT "$tmp/$f" "/lib/firmware/$f" 644; done
    t2s_push $FEAT "$here/t2s-vibrad.c" /usr/local/src/t2s-vibrad.c 644
    t2s_exec 'gcc -O2 -Wall -o /usr/libexec/t2s-vibrad.new /usr/local/src/t2s-vibrad.c && mv /usr/libexec/t2s-vibrad.new /usr/libexec/t2s-vibrad && echo /usr/libexec/t2s-vibrad >> /var/lib/t2s-features/haptics-vibra.files && sync'
    t2s_push $FEAT "$here/71-t2s-vibra.rules" /etc/udev/rules.d/71-t2s-vibra.rules 644
    t2s_push $FEAT "$here/t2s-vibra.confd" /etc/conf.d/t2s-vibra 644
    t2s_push $FEAT "$here/t2s-vibra.initd" /etc/init.d/t2s-vibra 755
    echo "stage1 done. Reboot (user present), then: $0 enable"
    ;;
enable)
    t2s_exec 'dmesg | grep "cs40l2x 0-0040:" | tail -5; dmesg | grep -q "cs40l2x 0-0040: Firmware revision" || { echo "firmware NOT loaded, not enabling"; exit 1; }
      udevadm control --reload && rc-update add t2s-vibra default && rc-service t2s-vibra start && sleep 1 && grep -l t2s-vibrator /sys/class/input/input*/name'
    echo "now restart feedbackd's session (log out/in) or reboot so it picks up the device; test: see README"
    ;;
*) echo "usage: $0 [stage1|enable]"; exit 2 ;;
esac
