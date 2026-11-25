#!/bin/sh
# t2s-lhd-run.sh — run Broadcom lhd (Android vendor binary) in the bionic mini-root /opt/t2s-android.
# Phase 2b, run as root WITH THE USER PRESENT. Not a service yet, no boot hook.
# Usage: sudo t2s-lhd-run.sh [start|stop|status]
# Needs: broadcom-sensorhub.ko loaded (/dev/ttyBCM, /dev/bbd_*). Logs: /var/log/t2s-lhd.log
R=/opt/t2s-android
LOG=/var/log/t2s-lhd.log
PIDF=/run/t2s-lhd.pid

mnt() { mountpoint -q "$R/$1" || mount --bind "/$1" "$R/$1"; }
umnt() { mountpoint -q "$R/$1" && umount "$R/$1"; }

case "${1:-start}" in
start)
	[ -c /dev/ttyBCM ] || { echo "no /dev/ttyBCM (module not loaded)"; exit 1; }
	[ -f "$R/vendor/bin/hw/lhd" ] || install -m 0755 "$R/vendor/bin/hw/lhd.noexec" "$R/vendor/bin/hw/lhd"
	for d in dev sys proc; do mnt $d; done
	echo "=== $(date) start" >> "$LOG"
	# no ld.config in the root: point the linker at the extracted libs explicitly
	# (env runs on the host; the root has no shell/env of its own)
	env -i LD_LIBRARY_PATH=/system/lib64:/vendor/lib64 PATH=/system/bin \
		"$(command -v chroot)" "$R" /system/bin/linker64 /vendor/bin/hw/lhd /vendor/etc/sensor/lhd.conf >> "$LOG" 2>&1 &
	echo $! > "$PIDF"
	echo "lhd pid $(cat $PIDF), log $LOG"
	;;
stop)
	[ -f "$PIDF" ] && kill "$(cat $PIDF)" 2>/dev/null; rm -f "$PIDF"
	sleep 1
	for d in proc sys dev; do umnt $d; done
	;;
status)
	[ -f "$PIDF" ] && kill -0 "$(cat $PIDF)" 2>/dev/null && echo "running $(cat $PIDF)" || echo stopped
	tail -n 20 "$LOG" 2>/dev/null
	;;
esac
