# phone/phase3.sh: GNOME Mobile touch fixes: overlays (logout, PIN keypad) + stuck-cursor udev rule.
. /tmp/t2s-bundle/phone/lib.sh
D=/usr/local/share/gnome-t2s/overlay
# OSK is stock since 2026-11-25: keyboard.js and inputMethod.js overlays are no longer deployed.
for f in ui/main.js ui/unlockDialog.js gdm/authPrompt.js; do
	ins 644 $F/gnome/overlay/$f $D/$f
done
ins 755 $F/gnome/gnome-t2s-gdm-session /usr/local/bin/gnome-t2s-gdm-session
ins 644 $F/gnome/90-t2s-ignore-touchpad.rules /etc/udev/rules.d/90-t2s-ignore-touchpad.rules
udevadm control --reload
sync
say "phase3 done: overlays apply at the next gnome-shell start (restarting the login screen now); the udev rule fully applies after the next reboot"
rc-service t2s-dm restart
