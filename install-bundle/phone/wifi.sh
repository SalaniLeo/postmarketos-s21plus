# phone/wifi.sh: bare rootfs only. Copy the Wi-Fi firmware and load dhd_bcm4375 from the staged
# kernel modules in /tmp/m. NEVER copies modules into /lib/modules (udev autoload -> bootloop).
. /tmp/t2s-bundle/phone/lib.sh
KV=5.4.302-ProtonPlus-v6.1.0
[ "$(uname -r)" = "$KV" ] || die "kernel $(uname -r) is not $KV: flash kernels/r22 first"
if [ -d /sys/class/net/wlan0 ]; then say "wlan0 already present"; exit 0; fi
[ -f /tmp/m/lib/modules/$KV/modules.dep ] || die "/tmp/m not staged (install.sh wifi pushes it)"
for f in bcmdhd_clm.blob bcmdhd_sta.bin_b1 nvram.txt_1rh_es43_b1 nvram.txt_CS01_semco_b1; do
	[ -e /lib/firmware/$f ] || ins 644 $F/wifi/$f /lib/firmware/$f
done
modprobe -d /tmp/m -S $KV dhd_bcm4375
for i in $(seq 1 20); do [ -d /sys/class/net/wlan0 ] && break; sleep 1; done
[ -d /sys/class/net/wlan0 ] || die "wlan0 did not appear (dmesg | grep dhd)"
say "wlan0 up. Now connect (you type the Wi-Fi password):"
say "  ssh -t user@172.16.42.1 'sudo nmcli device wifi connect \"<ssid>\" --ask'"
