# phone/phase2.sh: GNOME Mobile + GDM (t2s-dm) + Panfrost GPU (Mesa G78 relabel) + patched bubblewrap/GTK4.
. /tmp/t2s-bundle/phone/lib.sh
[ -e /etc/init.d/t2s-gpu ] || die "device package missing: run phase1 first"
lsmod | grep -q "^dpu " || die "display stack not loaded: reboot after phase1 (ssh user@172.16.42.1 'sync; sudo reboot'), then re-run"
apk add postmarketos-ui-gnome-mobile '!postmarketos-ui-gnome-mobile-openrc' '!postmarketos-config-nftables-rdpserver' mesa-demos
sync
no_usb_signaller
# patched bubblewrap (glycin needs it on kernel 5.4: icons + wallpaper) and GTK4 label touch fix
apk add --allow-untrusted /tmp/pkgs/gnome/bubblewrap-0.13.1-r100.apk /tmp/pkgs/gnome/gtk4.0-4.24.1-r1.apk /tmp/pkgs/gnome/gtk4.0-lang-4.24.1-r1.apk
sync
bwrap --unshare-all --ro-bind / / true || die "bwrap test failed: bubblewrap r100 not active"
no_usb_signaller
G=$F/gdm
ins 644 $G/custom.conf /etc/gdm/custom.conf
ins 644 $G/dconf-profile-gdm /etc/dconf/profile/gdm
ins 644 $G/00-t2s /etc/dconf/db/gdm.d/00-t2s
dconf update; sync
ins 755 $F/gnome/gnome-t2s-gdm-session /usr/local/bin/gnome-t2s-gdm-session
ins 644 $G/gnome-mobile-t2s.desktop /usr/share/wayland-sessions/gnome-mobile-t2s.desktop
ins 755 $G/t2s-dm.initd /etc/init.d/t2s-dm
ins 755 $G/t2s-dm-guard /usr/local/sbin/t2s-dm-guard
ins 755 $G/t2s-dm-reset /usr/local/sbin/t2s-dm-reset
ins 755 $G/t2s-dm-guard.start /etc/local.d/t2s-dm-guard.start
ins 644 $F/gnome/90_t2s-gnome-mobile.gschema.override /usr/share/glib-2.0/schemas/90_t2s-gnome-mobile.gschema.override
glib-compile-schemas /usr/share/glib-2.0/schemas; sync
mkdir -p /var/lib/t2s-dm-guard/orig-sessions
for s in wayland-sessions/gnome.desktop wayland-sessions/gnome-wayland.desktop wayland-sessions/gnome-classic.desktop xsessions/gnome.desktop xsessions/gnome-xorg.desktop; do
	[ -f /usr/share/$s ] && mv /usr/share/$s /var/lib/t2s-dm-guard/orig-sessions/$(echo $s | tr / _) && say "hidden $s"
done
AS=/var/lib/AccountsService/users/$PU
if [ ! -f $AS ]; then
	mkdir -p /var/lib/AccountsService/users
	printf '[User]\nSession=gnome-mobile-t2s\nXSession=gnome-mobile-t2s\nSystemAccount=false\n' > $AS
	chmod 600 $AS
fi
# Mesa 26.3 table layout: device 16-r1 ships the fixed script; run it now
/usr/libexec/t2s-mesa-g78 || die "t2s-mesa-g78 failed"
# post-install only enables these when greetd exists; enable directly (not via sudo -E/PERSIST)
rc_on t2s-drm; rc_on t2s-gpu; rc_on t2s-dm
sync
rc-service t2s-drm start
rc-service t2s-gpu start
rc-service t2s-dm restart
rc-update show default | grep -E 't2s-dm|t2s-drm|t2s-gpu|usb-signaller|sshd' || true
say "phase2 done: GDM greeter should be on the panel. Log in once on the phone before phase6/phase7."
