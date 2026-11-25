#!/bin/sh
# install.sh (LAPTOP): install the samsung-t2s (Galaxy S21+) userspace on a freshly flashed phone.
#   ./install.sh [--dry-run] phase0|wifi|phase1|phase2|phase3|quick-settings|phase4|...|phase7|camera|phase8|all [more phases]
#   all = phase1 phase2 phase3 quick-settings phase4..phase7 camera phase8 (stops after phase1 until you reboot; phases are idempotent)
# Never flashes, never reboots, never plays audio. Env: T2S_HOST (default user@172.16.42.1).
set -e
B=$(cd "$(dirname "$0")" && pwd)
H=${T2S_HOST:-user@172.16.42.1}
KV=5.4.302-ProtonPlus-v6.1.0
DRY=0

die() { echo "install.sh: ERROR: $*" >&2; exit 1; }
x() { if [ "$DRY" = 1 ]; then echo "+ $*"; else sh -c "$*"; fi; }

usage() {
	sed -n '2,5p' "$0"
	echo "phases: phase0 (print manual steps) wifi phase1 phase2 phase3 quick-settings phase4 phase5 phase6 phase7 camera phase8 all"
	exit 1
}

check_bundle() {
	(cd "$B" && sha256sum -c --quiet SHA256SUMS) || die "bundle files do not match SHA256SUMS"
}

check_access() {
	[ "$DRY" = 1 ] && { echo "+ ssh -o BatchMode=yes $H sudo -n true"; return 0; }
	ssh -o BatchMode=yes -o ConnectTimeout=8 "$H" sudo -n true 2>/dev/null ||
		die "no key-based ssh or passwordless sudo on $H: do the access steps in './install.sh phase0'"
}

PUSHED=0
push_bundle() {
	[ "$PUSHED" = 1 ] && return 0
	x "tar -C '$B' -cf - phone files | ssh $H 'rm -rf /tmp/t2s-bundle && mkdir -p /tmp/t2s-bundle && tar -C /tmp/t2s-bundle -xf - && sync'"
	PUSHED=1
}

# /tmp on the phone is tmpfs: it is empty after every reboot, so push again each time
push_pkgs() {
	x "tar -C '$B/pkgs' -cf - $* | ssh $H 'mkdir -p /tmp/pkgs && tar -C /tmp/pkgs -xf - && sync'"
}

on_phone() {
	push_bundle
	echo "== $1 on $H (script: phone/$1.sh)"
	x "ssh $H 'sudo sh /tmp/t2s-bundle/phone/$1.sh'"
}

wait_login() {
	[ "$DRY" = 1 ] && { echo "+ (wait until user is logged in to GNOME on the phone)"; return 0; }
	sleep 15
	until ssh "$H" 'pgrep -u user -x gnome-shell' >/dev/null 2>&1; do
		echo "log in on the phone (GDM login screen); waiting 10 s..."
		sleep 10
	done
}

phase0() {
	cat <<EOF
=== phase0: manual steps (YOU do these; nothing here is run by this script) ===
1. Flash (phone in Download mode; never touch EFS/SEC_EFS/CPEFS/BOOTLOADER/PARAM/UP_PARAM/RADIO):
   heimdall flash --BOOT $B/flash/boot.img --VENDOR_BOOT $B/flash/vendor_boot.img
   heimdall flash --USERDATA $(dirname "$B")/images/rootfs-sparse.img
   (rootfs-sparse.img is not in the bundle: 696 MB, sha256 in README.md. A USERDATA flash wipes
   key, sudo and all setup. vbmeta-disabled was flashed once in 2026-11; only re-flash it if stock vbmeta came back.)
2. Access (you type the phone password yourself):
   ssh-keygen -R 172.16.42.1
   ssh-copy-id -o StrictHostKeyChecking=accept-new -o IdentitiesOnly=yes $H
   ssh -t $H 'echo "user ALL=(ALL) NOPASSWD: ALL" | sudo tee /etc/sudoers.d/t2s-nopasswd && sudo chmod 440 /etc/sudoers.d/t2s-nopasswd && sync'
   Host side, if ping 172.16.42.1 fails: sudo ip addr add 172.16.42.2/24 dev <usb iface>
3. Wi-Fi on the bare rootfs: ./install.sh wifi   (copies Wi-Fi firmware, stages r22 modules in /tmp/m,
   modprobe -d /tmp/m -S $KV dhd_bcm4375; NEVER into /lib/modules), then you type the Wi-Fi password:
   ssh -t $H 'sudo nmcli device wifi connect "<ssid>" --ask'
4. ./install.sh phase1, then reboot yourself: ssh $H 'sync; sudo reboot'
   After every reboot: reconnect Wi-Fi with the nmcli line above if it did not come back.
5. ./install.sh phase2 phase3 quick-settings phase4 phase5 phase6 phase7 camera phase8   (or: ./install.sh all)
   Log in on the phone when phase2 has started GDM; phase3 and quick-settings each restart the login screen
   (GNOME Shell must restart to load overlays/extensions): log in again each time. The script waits.
Always 'sync' before a reboot or a flash.
EOF
}

wifi() {
	check_access
	T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
	x "tar -xzf '$B/pkgs/linux-samsung-p3s-5.4.302-r22.apk' -C '$T' lib/modules 2>/dev/null || true"
	[ "$DRY" = 1 ] || [ -f "$T/lib/modules/$KV/modules.dep" ] || die "could not extract modules from the r22 apk"
	x "tar -C '$T' -cf - lib | ssh $H 'rm -rf /tmp/m && mkdir -p /tmp/m && tar -C /tmp/m -xf - && sync'"
	on_phone wifi
}

phase1() {
	check_access
	push_pkgs device-samsung-t2s-16-r1.apk device-samsung-t2s-nonfree-firmware-16-r1.apk firmware-samsung-t2s-3-r0.apk linux-samsung-p3s-5.4.302-r22.apk
	on_phone phase1
}

phase2() { check_access; push_pkgs gnome; on_phone phase2; }
phase3() { check_access; on_phone phase3; }
quick_settings() { check_access; wait_login; on_phone quick-settings; }
phase4() { check_access; on_phone phase4; }
phase5() { check_access; on_phone phase5; }
phase6() { check_access; on_phone phase6; }
phase7() { check_access; wait_login; on_phone phase7; }
camera() { check_access; on_phone camera; }
phase8() { check_access; on_phone phase8; }

all() {
	phase1
	if [ "$DRY" = 0 ] && ! ssh "$H" 'lsmod | grep -q "^dpu "'; then
		echo "phase1 done. Reboot now (you): ssh $H 'sync; sudo reboot'; reconnect Wi-Fi if needed; then run ./install.sh all again."
		exit 0
	fi
	phase2; phase3; quick_settings; phase4; phase5; phase6; phase7; camera; phase8
}

[ $# -gt 0 ] || usage
[ "$1" = --dry-run ] && { DRY=1; shift; }
[ $# -gt 0 ] || usage
for p in "$@"; do
	case $p in phase0|wifi|phase[1-8]|quick-settings|camera|all) ;; *) usage ;; esac
done
check_bundle
for p in "$@"; do
	if [ "$p" = quick-settings ]; then quick_settings; else $p; fi
done
