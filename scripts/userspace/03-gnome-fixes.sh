#!/bin/sh
# Part of the userspace series scripts/userspace/01-07; automated with the other steps in install-bundle (phase3).
# 03-gnome-fixes.sh (laptop): restore the GNOME Mobile touch fixes on the phone (GM11/13/14/15/17 overlays + stuck-cursor udev rule).
# Overlays take effect at the next gnome-shell start (log out/in, or rc-service t2s-dm restart).
# Revert: delete the G_RESOURCE_OVERLAYS lines in /usr/local/bin/gnome-t2s-gdm-session, or rm -r /usr/local/share/gnome-t2s.
set -e
H=user@172.16.42.1
C=$(cd "$(dirname "$0")/../gnome-mobile/gnome-config" && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p $T/o/ui $T/o/gdm
cp $C/logout/main.js $T/o/ui/main.js
cp $C/overlay/ui/unlockDialog.js $T/o/ui/unlockDialog.js
cp $C/overlay/gdm/authPrompt.js $T/o/gdm/authPrompt.js
cp $C/gnome-t2s-gdm-session $T/o/gnome-t2s-gdm-session
cat > $T/o/90-t2s-ignore-touchpad.rules <<'RULES'
ACTION=="add|change", SUBSYSTEM=="input", ATTRS{name}=="sec_touchpad", ENV{LIBINPUT_IGNORE_DEVICE}="1"
ACTION=="add|change", SUBSYSTEM=="input", ATTRS{name}=="sec_touchscreen", ENV{ID_INPUT_MOUSE}=""
RULES
tar -C $T -cf - o | ssh $H 'rm -rf /tmp/o; tar -C /tmp -xf -'
ssh $H 'sudo sh -s' <<'REMOTE'
set -e
D=/usr/local/share/gnome-t2s/overlay
# OSK is stock since 2026-11-25: keyboard.js and inputMethod.js overlays are no longer deployed.
for f in ui/main.js ui/unlockDialog.js gdm/authPrompt.js; do install -D -m 644 /tmp/o/$f $D/$f; done
install -m 755 /tmp/o/gnome-t2s-gdm-session /usr/local/bin/gnome-t2s-gdm-session
install -D -m 644 /tmp/o/90-t2s-ignore-touchpad.rules /etc/udev/rules.d/90-t2s-ignore-touchpad.rules
sync; udevadm control --reload; echo ok; find $D -type f | wc -l
REMOTE
