#!/bin/sh
# Part of the userspace series scripts/userspace/01-07; automated with the other steps in install-bundle (phase2).
# 02-gnome-gdm.sh: deploy the GNOME Mobile + GDM setup on the fresh rootfs (run on the LAPTOP).
# NOTE: --persist did not work through sudo-rs (run the rc-update lines directly), and gdm/files/00-t2s lacks the
# [org/gnome/desktop/sound] event-sounds=false section added in step 06. Superseded by install-bundle phase2.
#   scripts/userspace/02-gnome-gdm.sh            copy files, NOTHING enabled at boot
#   scripts/userspace/02-gnome-gdm.sh --persist  also rc-update add t2s-dm t2s-drm t2s-gpu (after a manual test worked)
# Prereq: apk add postmarketos-ui-gnome-mobile '!postmarketos-ui-gnome-mobile-openrc' '!postmarketos-config-nftables-rdpserver'
# (see scripts/userspace/01-device-package.md); usb-signaller must NOT be in the default runlevel (kills USB networking).
set -e
H=user@172.16.42.1
G=$(cd "$(dirname "$0")/../gnome-mobile" && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p $T/s
cp $G/gdm/files/custom.conf $G/gdm/files/dconf-profile-gdm $G/gdm/files/00-t2s $G/gdm/files/gnome-t2s-gdm-session \
   $G/gdm/files/gnome-mobile-t2s.desktop $G/gdm/files/t2s-dm-guard.start $G/gdm/t2s-dm.initd $G/gdm/t2s-dm-guard \
   $G/gdm/t2s-dm-reset $G/gnome-config/90_t2s-gnome-mobile.gschema.override $T/s/
tar -C $T -cf - s | ssh $H 'rm -rf /tmp/s; tar -C /tmp -xf -'
ssh $H "PERSIST=$([ "$1" = --persist ] && echo 1 || echo 0) sudo -E sh -s" <<'REMOTE'
set -e
F=/tmp/s
ins() { install -D -m "$1" "$2" "$3"; sync; [ -s "$3" ] || { echo "FAILED $3"; exit 1; }; echo "installed $3"; }
ins 644 $F/custom.conf /etc/gdm/custom.conf
ins 644 $F/dconf-profile-gdm /etc/dconf/profile/gdm
ins 644 $F/00-t2s /etc/dconf/db/gdm.d/00-t2s
dconf update; sync
ins 755 $F/gnome-t2s-gdm-session /usr/local/bin/gnome-t2s-gdm-session
ins 644 $F/gnome-mobile-t2s.desktop /usr/share/wayland-sessions/gnome-mobile-t2s.desktop
ins 755 $F/t2s-dm.initd /etc/init.d/t2s-dm
ins 755 $F/t2s-dm-guard /usr/local/sbin/t2s-dm-guard
ins 755 $F/t2s-dm-reset /usr/local/sbin/t2s-dm-reset
ins 755 $F/t2s-dm-guard.start /etc/local.d/t2s-dm-guard.start
ins 644 $F/90_t2s-gnome-mobile.gschema.override /usr/share/glib-2.0/schemas/90_t2s-gnome-mobile.gschema.override
glib-compile-schemas /usr/share/glib-2.0/schemas; sync
mkdir -p /var/lib/t2s-dm-guard/orig-sessions
for s in wayland-sessions/gnome.desktop wayland-sessions/gnome-wayland.desktop wayland-sessions/gnome-classic.desktop xsessions/gnome.desktop xsessions/gnome-xorg.desktop; do
  [ -f /usr/share/$s ] && mv /usr/share/$s /var/lib/t2s-dm-guard/orig-sessions/$(echo $s | tr / _) && echo "hidden $s"
done
AS=/var/lib/AccountsService/users/user
[ -f $AS ] || { mkdir -p /var/lib/AccountsService/users; printf '[User]\nSession=gnome-mobile-t2s\nXSession=gnome-mobile-t2s\nSystemAccount=false\n' > $AS; chmod 600 $AS; }
rc-update del usb-signaller default 2>/dev/null || true
if [ "$PERSIST" = 1 ]; then rc-update add t2s-dm default; rc-update add t2s-drm default; rc-update add t2s-gpu default; fi
sync; rc-update show default | grep -E "t2s-dm|t2s-drm|t2s-gpu|gdm|usb-sig|sshd" || true
REMOTE
