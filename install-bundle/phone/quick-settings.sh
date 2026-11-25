# phone/quick-settings.sh: Quick Settings extensions (Auto brightness, Battery protection 80%, Flashlight),
# t2s-batlimit CLI, torch LED adapter + guarded t2s-torch service. Never switches the torch on.
# Extensions load only after a GNOME Shell restart: this phase restarts t2s-dm at the end (log in again).
. /tmp/t2s-bundle/phone/lib.sh
Q=$F/quick-settings
KV=5.4.302-ProtonPlus-v6.1.0
[ "$(modinfo -F vermagic $Q/t2s_torch.ko | cut -d' ' -f1)" = "$KV" ] || die "t2s_torch.ko vermagic does not match $KV"
[ "$(uname -r)" = "$KV" ] || die "kernel $(uname -r) is not $KV"
user_env || die "log in to GNOME on the phone first (extensions are enabled in the user session)"
# battery protection: the root service t2s-batlimit ships in device-samsung-t2s (flag /var/lib/t2s-batlimit/enabled -> 80/0)
ins 755 $Q/t2s-batlimit /usr/local/bin/t2s-batlimit
# flashlight
ins 644 $Q/t2s_torch.ko /usr/lib/t2s-torch/t2s_torch.ko
ins 755 $Q/t2s-torch /usr/local/bin/t2s-torch
ins 755 $Q/t2s-torch.initd /etc/init.d/t2s-torch
HM=/home/$PU
ins 644 $Q/t2s-torch.desktop $HM/.local/share/applications/t2s-torch.desktop
E=$HM/.local/share/gnome-shell/extensions
mkdir -p $E
for u in t2s-autobrightness@local t2s-batlimit@local t2s-flashlight@local; do
	rm -rf $E/$u; cp -r $Q/ext/$u $E/$u; say "extension $u"
done
chown -R "$PU:$PU" $HM/.local/share/applications $HM/.local/share/gnome-shell
sync
rc_on t2s-batlimit
rc_on t2s-torch
rc-service t2s-batlimit status >/dev/null 2>&1 || rc-service t2s-batlimit start
if ! rc-service t2s-torch status >/dev/null 2>&1; then
	[ -e /var/lib/t2s-torch/disabled ] && die "torch guard: /var/lib/t2s-torch/disabled exists; review failed-* there, remove disabled + failed-*, re-run"
	rc-service t2s-torch start
fi
L=/sys/class/leds/s21plus:white:torch/brightness
[ "$(cat $L)" = 0 ] || die "torch LED is not off ($L)"
for u in t2s-autobrightness@local t2s-batlimit@local t2s-flashlight@local; do enable_ext $u; done
say "enabled-extensions: $(as_user gsettings get org.gnome.shell enabled-extensions)"
sync
say "quick-settings done: restarting the login screen so GNOME Shell loads the extensions; log in again"
rc-service t2s-dm restart
