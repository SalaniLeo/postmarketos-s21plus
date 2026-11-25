# phone/phase8.sh: checks, PASS/FAIL table. Read-only except the t2s-batlimit on/off round trip,
# which restores the previous battery-protection setting at the end.
. /tmp/t2s-bundle/phone/lib.sh
FAILS=0
chk() { if eval "$2" >/dev/null 2>&1; then printf 'PASS  %s\n' "$1"; else printf 'FAIL  %s\n' "$1"; FAILS=$((FAILS+1)); fi; }
inrl() { rc-update show default | grep -qE "^ *$1 \|"; }
chk "kernel 5.4.302-ProtonPlus-v6.1.0 (#$(uname -v | cut -d' ' -f1))" '[ "$(uname -r)" = 5.4.302-ProtonPlus-v6.1.0 ]'
chk "linux-samsung-p3s r22 apk"           'apk list -I | grep -q "^linux-samsung-p3s-5.4.302-r22 "'
chk "device-samsung-t2s 16-r1"            'apk list -I | grep -q "^device-samsung-t2s-16-r1 "'
chk "firmware-samsung-t2s 3-r0"           'apk list -I | grep -q "^firmware-samsung-t2s-3-r0 "'
chk "bubblewrap r100 + bwrap works"       'apk list -I | grep -q "^bubblewrap-0.13.1-r100 " && bwrap --unshare-all --ro-bind / / true'
chk "gtk4.0 4.24.1-r1"                    'apk list -I | grep -q "^gtk4.0-4.24.1-r1 "'
for s in sshd t2s-display t2s-touch t2s-bluetooth t2s-drm t2s-gpu t2s-dm t2s-audio t2s-sensorhub iio-sensor-proxy; do
	chk "service $s in default + started" "inrl $s && rc-service $s status"
done
chk "no dropbear in default"              '! inrl dropbear'
chk "no usb-signaller in default"         '! inrl usb-signaller'
chk "/dev/dri/card0 + renderD128"         '[ -e /dev/dri/card0 ] && [ -e /dev/dri/renderD128 ]'
chk "panfrost bound to 18500000.mali"     '[ -e /sys/bus/platform/drivers/panfrost/18500000.mali ]'
chk "eglinfo renderer Panfrost"           'eglinfo -B 2>/dev/null | grep -q "renderer: .*Panfrost"'
chk "gnome-shell running (user)"          'pgrep -u "$PU" -x gnome-shell'
chk "GNOME overlays present (5)"          '[ "$(find /usr/local/share/gnome-t2s/overlay -name "*.js" | wc -l)" = 5 ]'
chk "wlan0 present"                       '[ -d /sys/class/net/wlan0 ]'
chk "hci0 present"                        '[ -e /sys/class/bluetooth/hci0 ]'
chk "sensor hub ready marker"             '[ -e /var/lib/t2s-sensorhub/ready ] && [ ! -e /var/lib/t2s-sensorhub/disabled ]'
chk "light proxy command path"            'grep -q "^command=\"/usr/local/libexec/iio-sensor-proxy-t2s\"" /etc/init.d/iio-sensor-proxy'
chk "T2S_LIGHT_SCALE set"                 'grep -q "^export T2S_LIGHT_SCALE=" /etc/conf.d/iio-sensor-proxy'
chk "polkitd runs as polkitd"             'ps -o user,args | grep "[p]olkitd" | grep -q "^polkitd"'
chk "pkcheck has no Process not found"    '! pkcheck --action-id org.freedesktop.policykit.exec --process $$ 2>&1 | grep -q "Process not found"'
chk "T2S_AUDIO=yes"                       'grep -q "^T2S_AUDIO=yes" /etc/conf.d/t2s-audio'
chk "sound card UnboundPrince"            'grep -q UnboundPrince /proc/asound/cards'
chk "UCM Comment Speakers"                'grep -q "Comment \"Speakers\"" /usr/share/alsa/ucm2/Samsung/t2s/HiFi.conf'
if user_env; then
	PA() { sudo -u "$PU" env HOME="/home/$PU" XDG_RUNTIME_DIR="$SESS_RT" "$@"; }
	for s in $(PA pactl list short sinks 2>/dev/null | cut -f2); do
		chk "sink $s muted"    '[ "$(PA pactl get-sink-mute '"$s"')" = "Mute: yes" ]'
		chk "sink $s volume 0" 'PA pactl get-sink-volume '"$s"' | grep -q " 0%"'
	done
	chk "event-sounds false" '[ "$(as_user gsettings get org.gnome.desktop.sound event-sounds)" = false ]'
	chk "ambient-enabled true" '[ "$(as_user gsettings get org.gnome.settings-daemon.plugins.power ambient-enabled)" = true ]'
	for u in t2s-autobrightness@local t2s-batlimit@local t2s-flashlight@local; do
		chk "extension $u ACTIVE" 'as_user gnome-extensions info '"$u"' | grep -q "State: ACTIVE"'
	done
else
	echo "SKIP  pulse/gsettings checks: nobody logged in"
fi
chk "service t2s-batlimit + t2s-torch started" 'inrl t2s-batlimit && rc-service t2s-batlimit status && inrl t2s-torch && rc-service t2s-torch status'
chk "service t2s-camera + t2s-camd started" 'inrl t2s-camera && rc-service t2s-camera status && inrl t2s-camd && rc-service t2s-camd status'
chk "camera loaded (ready, not disabled)" '[ -e /var/lib/t2s-camera/ready ] && [ ! -e /var/lib/t2s-camera/disabled ] && grep -q "^fimc_is " /proc/modules'
if user_env; then
	chk "PipeWire source Front camera"    'as_user wpctl status | grep -q "Front camera"'
fi
chk "torch LED exists, brightness 0"      '[ "$(cat /sys/class/leds/s21plus:white:torch/brightness)" = 0 ]'
# battery limit round trip (restores the previous setting)
BL() { sudo -u "$PU" /usr/local/bin/t2s-batlimit "$@"; }
if [ -e /var/lib/t2s-batlimit/enabled ]; then BL_WAS=on; else BL_WAS=off; fi
chk "t2s-batlimit on -> knob 80"          'BL on && [ "$(cat /sys/class/power_supply/battery/batt_full_capacity)" = 80 ] && BL status | grep -q "protection: on"'
chk "t2s-batlimit off -> knob 0"          'BL off && [ "$(cat /sys/class/power_supply/battery/batt_full_capacity)" = 0 ] && BL status | grep -q "protection: off"'
BL $BL_WAS >/dev/null 2>&1 || true
echo "battery protection restored to: $BL_WAS"
echo "failures: $FAILS"
