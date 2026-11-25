#!/bin/sh
# Host-side workaround for this phone's invalid firmware CNTFRQ values.
# Kept outside /lib/modules: loaded only when the user starts Steam.
set -eu
D=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
C=$D/compat
if [ -d /sys/module/t2s_timer_fallback ]; then
	exit 0
fi
if [ ! -r "$C/kernel-release" ] || [ ! -r "$C/kernel-version" ] ||
   [ "$(uname -r)" != "$(cat "$C/kernel-release")" ] ||
   [ "$(uname -v)" != "$(cat "$C/kernel-version")" ]; then
	echo "Steam timer workaround has not been validated for this kernel; rebuild and test it first." >&2
	exit 1
fi
expected=41ceda569a5ffb325afba9f0d9581381e0ab55516f65841eacd4b0ee17640f9d
actual=$(sha256sum "$C/t2s_timer_fallback.ko")
if [ "${actual%% *}" != "$expected" ]; then
	echo "Steam timer workaround checksum differs from the tested module." >&2
	exit 1
fi
exec sudo -n insmod "$C/t2s_timer_fallback.ko"
