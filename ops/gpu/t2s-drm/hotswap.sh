#!/bin/sh
# Swap the running t2s_drm for a test build (or back), without flashing.
# Usage: hotswap.sh test [ko]   - load ./t2s_drm.ko (from /tmp on the phone, stats on)
#        hotswap.sh restore    - reload the packaged r22 module
# Ends and restarts the GNOME session (gdm). Reboot also restores r22.
set -eu
PHONE=${PHONE:-user@172.16.42.1}
KO=${2:-$(dirname "$0")/t2s_drm.ko}
case "${1:-}" in
test)
	scp -q "$KO" "$PHONE:/tmp/t2s_drm-test.ko"
	ssh "$PHONE" 'set -e
		sudo rc-service gdm stop; sleep 3
		sudo rmmod t2s_drm || { sudo rc-service gdm start; echo "rmmod failed, session restarted on the old module"; exit 1; }
		sudo insmod /tmp/t2s_drm-test.ko stats=240
		sudo rc-service gdm start
		dmesg | grep t2s_drm | tail -5'
	;;
restore)
	ssh "$PHONE" 'set -e
		sudo rc-service gdm stop; sleep 3
		sudo rmmod t2s_drm || { sudo rc-service gdm start; echo "rmmod failed, session restarted on the old module"; exit 1; }
		sudo modprobe t2s_drm
		sudo rc-service gdm start
		dmesg | grep t2s_drm | tail -3'
	;;
*)
	echo "usage: $0 test [ko] | restore" >&2; exit 2 ;;
esac
