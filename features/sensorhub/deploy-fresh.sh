#!/bin/sh
# deploy-fresh.sh (laptop): install the sensor hub / autorotate stack on a freshly installed phone.
#   ./deploy-fresh.sh            copy everything, do NOT enable at boot
#   (then on the phone) sudo rc-service t2s-sensorhub start ; and when it works: sudo rc-update add t2s-sensorhub default
# Needs: kernel r19+ (same vermagic as src/*.ko), iio-sensor-proxy + uinput, GNOME. bin/ = compiled bridge helpers (see README).
set -e
H=user@172.16.42.1
S=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p $T/p/lib $T/p/root/system/bin $T/p/root/system/lib64 $T/p/root/vendor/bin/hw $T/p/root/vendor/etc/sensor
cp $S/src/sensors_core.ko $S/src/broadcom-sensorhub.ko $S/bin/t2s-accel-bridge $S/bin/t2s-tablet-mode $S/t2s-sensorhub-run.py $S/lhd/t2s-lhd-run.sh $T/p/lib/
cp $S/t2s-sensorhub.initd $S/t2s-sensorhub.confd $T/p/
cp $S/blobs/gsi-rp1a/system/bin/linker64 $T/p/root/system/bin/
cp $S/blobs/gsi-rp1a/system/lib64/* $T/p/root/system/lib64/
cp $S/blobs/lhd $T/p/root/vendor/bin/hw/lhd.noexec
cp $S/blobs/lhd.conf $T/p/root/vendor/etc/sensor/lhd.conf
tar -C $T -cf - p | ssh $H 'rm -rf /tmp/p; tar -C /tmp -xf -'
ssh $H 'sudo sh -s' <<'REMOTE'
set -e
mkdir -p /usr/lib/t2s-sensorhub /var/lib/t2s-sensorhub
cp /tmp/p/lib/* /usr/lib/t2s-sensorhub/
chmod 755 /usr/lib/t2s-sensorhub/t2s-accel-bridge /usr/lib/t2s-sensorhub/t2s-tablet-mode /usr/lib/t2s-sensorhub/t2s-sensorhub-run.py /usr/lib/t2s-sensorhub/t2s-lhd-run.sh
chmod 644 /usr/lib/t2s-sensorhub/*.ko
R=/opt/t2s-android
mkdir -p $R/dev $R/sys $R/proc $R/vendor/lib64
# lhd flock()s a .lhd.lock below /data and refuses to start ("already running") when it cannot create it
mkdir -p $R/data/system/gps $R/data/gps/log $R/data/vendor/gps $R/data/etc
chmod -R 777 $R/data
cp -a /tmp/p/root/. $R/
chmod 755 $R/system/bin/linker64 $R/vendor/bin/hw/lhd.noexec
install -m 755 /tmp/p/t2s-sensorhub.initd /etc/init.d/t2s-sensorhub
install -m 644 /tmp/p/t2s-sensorhub.confd /etc/conf.d/t2s-sensorhub
sync; echo deployed; ls /usr/lib/t2s-sensorhub; find $R -type f | wc -l
REMOTE
