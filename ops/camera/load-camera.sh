#!/bin/sh
# Laptop: push and load the camera stack on the running r22 phone (after any reboot; /tmp is tmpfs).
# Modules never go to /lib/modules. Firmware is in /lib/firmware (manifest /var/lib/t2s-features/camera-fw.files).
set -e
H=user@172.16.42.1
D=$(cd "$(dirname "$0")" && pwd)
ssh $H 'mkdir -p /tmp/camstage'
scp -q "$D/mcd-shim/t2s_mcd_shim.ko" "$D/csis-clr/t2s_csis_clr.ko" "$D/modules-r16/fimc-is.ko" "$D/modules-r16/is-actuator-ak737x.ko" "$D/modules-r16/is-cis-2ld.ko" \
    "$D/modules-r16/is-cis-3j1.ko" "$D/modules-r16/is-cis-gw2.ko" "$D/modules-r16/is-cis-imx563.ko" $H:/tmp/camstage/
ssh $H 'sudo sh -s' <<'REMOTE'
set -e
mkdir -p /tmp/m /run/udev/rules.d
mv /tmp/camstage/* /tmp/m/
[ -d /tmp/pstore-before ] || { mkdir -p /tmp/pstore-before; cp /sys/fs/pstore/* /tmp/pstore-before/ 2>/dev/null || true; }
sed '4a ATTR{name}=="exynos-is*", GOTO="persistent_v4l_end"' /usr/lib/udev/rules.d/60-persistent-v4l.rules > /run/udev/rules.d/60-persistent-v4l.rules
echo 'SUBSYSTEM=="video4linux", ATTR{name}=="exynos-is*", GROUP="root", MODE="0600", TAG-="uaccess"' > /run/udev/rules.d/99-exynos-is-lock.rules
udevadm control --reload
rc-service t2s-torch stop >/dev/null 2>&1 || true
# pipewire/wireplumber stay up: raw nodes are root-only and hidden by camd/51-t2s-hide-raw-camera-nodes.conf
echo 8 > /proc/sys/kernel/printk
sync
grep -q '^t2s_mcd_shim ' /proc/modules || insmod /tmp/m/t2s_mcd_shim.ko
grep -q '^fimc_is ' /proc/modules || insmod /tmp/m/fimc-is.ko
for m in is_cis_2ld is_cis_3j1 is_cis_gw2 is_cis_imx563; do
    f=/tmp/m/$(echo $m | tr _ -).ko
    grep -q "^$m " /proc/modules || { sleep 2; insmod $f; }
done
# is_sensor runtime resume fails at load (camif-wdma-module not probed yet) -> sticky runtime-PM error,
# csi s_power never runs, WDMA IP_PROCESSING stays 0, every frame DMA-aborts. Clear it (camera closed).
grep -q '^t2s_csis_clr ' /proc/modules || insmod /tmp/m/t2s_csis_clr.ko
echo 1 > /sys/module/t2s_csis_clr/parameters/rpmfix
# AF actuators (cannot be unloaded: builtin_i2c_driver). The front one (i2c-5) needs its pins muxed or
# its init NACKs and the front S_INPUT fails; iscap -K 5 redoes this before every front S_INPUT.
grep -q '^is_actuator_ak737x ' /proc/modules || insmod /tmp/m/is-actuator-ak737x.ko
echo 5 > /sys/module/t2s_csis_clr/parameters/i2con
sync
grep -E '^(t2s_mcd_shim|fimc_is|is_cis)' /proc/modules | cut -d' ' -f1
REMOTE
