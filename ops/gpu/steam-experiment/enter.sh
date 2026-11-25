#!/bin/sh
# Run a command in the Debian chroot as user (default) or root (-r).
# Usage: enter.sh [-r] [cmd ...]   (no cmd: bash)
R=/home/user/steam-exp/debian
U=10000
if [ "$1" = -r ]; then U=0; shift; fi
# Private mount namespace: the chroot mounts (proc, sysfs, dev...) must not show up in the host, or
# Flatpak (bwrap binds /home) fails with "Can't bind mount /home on /home ... Operation not permitted".
if [ -z "$T2S_NS" ]; then
	[ $U = 0 ] && set -- -r "$@"
	exec sudo unshare -m --propagation private /usr/bin/env T2S_NS=1 EXTRA_ENV="$EXTRA_ENV" BINFMT="$BINFMT" T2S_DISPLAY="${DISPLAY:-:0}" "$0" "$@"
fi
if [ "$1" = -r ]; then U=0; shift; fi
mnt() { mountpoint -q "$R$2" || { sudo mkdir -p "$R$2"; sudo mount $1 "$R$2"; }; }
mnt "-t proc proc" /proc
mnt "-t sysfs sys" /sys
mnt "--rbind /dev" /dev && sudo mount --make-rslave "$R/dev"
mnt "--bind /run/user/10000" /run/user/10000
mnt "--bind /tmp/.X11-unix" /tmp/.X11-unix
# box64/box32 binfmt (native x86 Linux games only; Proton ARM64 does not need it). Opt in with BINFMT=1.
# A binfmt_misc mount on the host /proc also breaks Flatpak, so it is not mounted by default.
if [ "$BINFMT" = 1 ]; then
	mountpoint -q /proc/sys/fs/binfmt_misc || sudo mount -t binfmt_misc binfmt_misc /proc/sys/fs/binfmt_misc
	for f in box32 box64; do
		[ -e /proc/sys/fs/binfmt_misc/$f ] || grep -v '^#' "$R/usr/lib/binfmt.d/$f.conf" | sudo tee /proc/sys/fs/binfmt_misc/register >/dev/null
	done
fi
sudo cp /etc/resolv.conf "$R/etc/resolv.conf"
# mutter leaves old Xwaylandauth files after logout: use the one of the running Xwayland, else the newest
XA=$(tr '\0' '\n' < /proc/$(pgrep -u user -x Xwayland | head -1)/cmdline 2>/dev/null | grep -A1 '^-auth$' | tail -1)
[ -f "$XA" ] || XA=$(ls -t /run/user/10000/.mutter-Xwaylandauth.* 2>/dev/null | head -1)
H=/home/user; [ $U = 0 ] && H=/root
[ $# = 0 ] && set -- bash
exec sudo chroot "$R" /usr/bin/setpriv --reuid=$U --regid=$U --clear-groups /usr/bin/env -i HOME=$H USER=$( [ $U = 0 ] && echo root || echo user) \
  PATH=/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin:/usr/games LANG=C.UTF-8 TERM=xterm \
  DISPLAY="${T2S_DISPLAY:-:0}" XAUTHORITY="$XA" WAYLAND_DISPLAY=wayland-0 XDG_RUNTIME_DIR=/run/user/10000 \
  $EXTRA_ENV "$@"
