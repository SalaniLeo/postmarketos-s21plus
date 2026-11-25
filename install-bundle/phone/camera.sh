# phone/camera.sh: front camera (HAL-free FIMC-IS stack) as a PipeWire source "Front camera".
# Source: ops/camera (capture/README.md, camd/README.md), features/camera-front/README.md.
# Installs modules + prebuilt iscap/t2s-camd to /usr/lib/t2s-camera (never /lib/modules), firmware to
# /lib/firmware, permanent udev rules, a system WirePlumber rule, guarded services t2s-camera + t2s-camd.
# The modules cannot be unloaded (AF actuator driver): rollback = disable the services and reboot.
. /tmp/t2s-bundle/phone/lib.sh
C=$F/camera
L=/usr/lib/t2s-camera
KV=5.4.302-ProtonPlus-v6.1.0
[ "$(uname -r)" = "$KV" ] || die "kernel $(uname -r) is not $KV"
command -v wireplumber >/dev/null || die "wireplumber missing: run phase2 first"
if [ -e /var/lib/t2s-camera/disabled ]; then
	ls -la /var/lib/t2s-camera
	die "a previous camera load failed (/var/lib/t2s-camera/disabled). Review failed-* and /var/log/t2s-camera.log, then rm /var/lib/t2s-camera/disabled and re-run"
fi

for f in t2s_mcd_shim.ko t2s_csis_clr.ko fimc-is.ko is-cis-2ld.ko is-cis-3j1.ko is-cis-gw2.ko is-cis-imx563.ko is-actuator-ak737x.ko; do
	ins 644 $C/$f $L/modules/$f
done
ins 755 $C/iscap $L/iscap
ins 755 $C/t2s-camd $L/t2s-camd

# camera firmware (Exynos-2100/android_vendor_samsung_p3s @469905d3); manifest for removal
mkdir -p /var/lib/t2s-features
: > /var/lib/t2s-features/camera-fw.files
for f in $C/firmware/*.bin; do
	ins 644 $f /lib/firmware/$(basename $f)
	echo /lib/firmware/$(basename $f) >> /var/lib/t2s-features/camera-fw.files
done

# udev: keep v4l_id away from the raw camera nodes (it opens every node at add) and lock them to root
V=/usr/lib/udev/rules.d/60-persistent-v4l.rules
[ -f $V ] || die "$V missing"
if ! grep -q exynos-is /etc/udev/rules.d/60-persistent-v4l.rules 2>/dev/null; then
	mkdir -p /etc/udev/rules.d
	sed '4a ATTR{name}=="exynos-is*", GOTO="persistent_v4l_end"' $V > /etc/udev/rules.d/60-persistent-v4l.rules
	grep -q 'exynos-is' /etc/udev/rules.d/60-persistent-v4l.rules || die "udev v4l override failed"
	say "installed /etc/udev/rules.d/60-persistent-v4l.rules (copy of $V + exynos-is skip)"
fi
ins 644 $C/99-t2s-exynos-is-lock.rules /etc/udev/rules.d/99-t2s-exynos-is-lock.rules
udevadm control --reload

# WirePlumber: hide the raw exynos-is / gdc V4L2 devices so apps only list t2s-camd's source
ins 644 $C/51-t2s-hide-raw-camera-nodes.conf /etc/wireplumber/wireplumber.conf.d/51-t2s-hide-raw-camera-nodes.conf

ins 755 $C/t2s-camera.initd /etc/init.d/t2s-camera
ins 644 $C/t2s-camera.confd /etc/conf.d/t2s-camera
ins 755 $C/t2s-camd.initd /etc/init.d/t2s-camd
ins 644 $C/t2s-camd.confd /etc/conf.d/t2s-camd
rc_on t2s-camera
rc_on t2s-camd

# a development copy of the daemon (ops/camera/camd/deploy.sh) would publish a second "Front camera"
pkill -u "$PU" -x t2s-camd 2>/dev/null && say "stopped the user-session dev t2s-camd" || true
sync

rc-service t2s-camera status >/dev/null 2>&1 || rc-service t2s-camera start || die "t2s-camera failed: see /var/log/t2s-camera.log"
[ -e /var/lib/t2s-camera/ready ] || die "no ready marker: see /var/log/t2s-camera.log"
rc-service t2s-camd status >/dev/null 2>&1 && rc-service t2s-camd restart || rc-service t2s-camd start
# WirePlumber reads the new rule at its next start: restart it in a live session (it respawns via the session)
if user_env; then
	pkill -u "$PU" -x wireplumber 2>/dev/null || true
	sleep 2
	pgrep -u "$PU" -x wireplumber >/dev/null || as_user sh -c 'nohup wireplumber >/dev/null 2>&1 &'
	for i in $(seq 1 15); do
		as_user wpctl status 2>/dev/null | grep -q "Front camera" && break
		sleep 2
	done
	as_user wpctl status 2>/dev/null | grep -q "Front camera" && say "PipeWire source \"Front camera\" is up" ||
		say "Front camera source not visible yet: see /var/log/t2s-camd.log (it appears once the user session runs PipeWire)"
else
	say "nobody logged in: the Front camera source appears after login"
fi
say "camera done: open GNOME Camera (or any PipeWire camera app) and pick \"Front camera\""
