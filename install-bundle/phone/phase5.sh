# phone/phase5.sh: sensor hub + autorotate (features/sensorhub/deploy-fresh.sh logic, prebuilt helpers, no compiler needed).
# Never rmmod the sensor modules: a reboot is the only clean way to remove them.
. /tmp/t2s-bundle/phone/lib.sh
S=$F/sensorhub
KV=5.4.302-ProtonPlus-v6.1.0
[ "$(uname -r)" = "$KV" ] || die "kernel $(uname -r) is not $KV"
[ -e /etc/init.d/iio-sensor-proxy ] || die "iio-sensor-proxy missing: run phase2 first"
if [ -e /var/lib/t2s-sensorhub/disabled ]; then
	ls -la /var/lib/t2s-sensorhub
	die "a previous sensor start failed (/var/lib/t2s-sensorhub/disabled). Review failed-* and /var/log/t2s-sensorhub.log, then: cd /var/lib/t2s-sensorhub && mkdir reviewed-\$(date +%Y%m%d-%H%M) && mv disabled failed-* reviewed-*/ ; then re-run phase5"
fi
L=/usr/lib/t2s-sensorhub
mkdir -p $L /var/lib/t2s-sensorhub
for f in sensors_core.ko broadcom-sensorhub.ko; do ins 644 $S/$f $L/$f; done
for f in t2s-accel-bridge t2s-tablet-mode t2s-sensorhub-run.py t2s-lhd-run.sh; do ins 755 $S/$f $L/$f; done
R=/opt/t2s-android
mkdir -p $R/dev $R/sys $R/proc $R/vendor/lib64
# lhd flock()s a .lhd.lock below /data; without it: "LHD Daemon Process is already running" -> guard writes disabled
mkdir -p $R/data/system/gps $R/data/gps/log $R/data/vendor/gps $R/data/etc
chmod -R 777 $R/data
cp -a $S/android/. $R/
chmod 755 $R/system/bin/linker64 $R/vendor/bin/hw/lhd.noexec
ins 755 $S/t2s-sensorhub.initd /etc/init.d/t2s-sensorhub
ins 644 $S/t2s-sensorhub.confd /etc/conf.d/t2s-sensorhub
rc_on t2s-sensorhub
rc_on iio-sensor-proxy
sync
if rc-service t2s-sensorhub status >/dev/null 2>&1; then
	say "t2s-sensorhub already started"
else
	touch /tmp/t2s-sensor-stamp
	rc-service t2s-sensorhub start
	say "waiting for the sensor hub (MCU ready + 30 s stable samples; up to 180 s)"
	for i in $(seq 1 90); do
		[ -n "$(find /var/lib/t2s-sensorhub/ready -newer /tmp/t2s-sensor-stamp 2>/dev/null)" ] && break
		[ -e /var/lib/t2s-sensorhub/disabled ] && die "sensor start failed: see /var/log/t2s-sensorhub.log"
		sleep 2
	done
fi
[ -e /var/lib/t2s-sensorhub/ready ] || die "no ready marker yet: see /var/log/t2s-sensorhub.log"
tail -n 5 /var/log/t2s-sensorhub.log || true
say "phase5 done: rotation toggle appears in GNOME once iio-sensor-proxy is restarted by the supervisor (after boot: ~1.5 min)"
