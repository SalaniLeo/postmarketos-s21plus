# phone/lib.sh: helpers sourced by the phone-side phase scripts (run as root via sudo).
# Never plays audio. Never reboots. Never touches partitions.
set -e
B=/tmp/t2s-bundle
F=$B/files
PU=${T2S_PHONE_USER:-user}

say() { echo "[t2s] $*"; }
die() { echo "[t2s] ERROR: $*" >&2; exit 1; }

[ "$(id -u)" = 0 ] || die "run as root (sudo)"
[ -d "$F" ] || die "$F missing: push the bundle first (install.sh does this)"

# ins MODE SRC DST: install a file, sync, and check it landed
ins() {
	install -D -m "$1" "$2" "$3"
	sync
	[ -s "$3" ] || die "install failed: $3"
	say "installed $3"
}

# backup_once FILE: keep the first original as FILE.before-t2s
backup_once() {
	[ -e "$1" ] && [ ! -e "$1.before-t2s" ] && cp -p "$1" "$1.before-t2s" && say "backup $1.before-t2s"
	return 0
}

# user_env: export the running GNOME session env for $PU (fails if nobody is logged in).
# Taken from xdg-desktop-portal-gnome of the CURRENT gnome-shell (a stale portal of an earlier session can
# survive a GDM restart), else from gnome-shell. Re-read after every GDM restart: the bus address changes.
user_env() {
	SH_PID=$(pgrep -u "$PU" -x gnome-shell | tail -n1)
	[ -n "$SH_PID" ] || return 1
	SESS_PID=$(pgrep -u "$PU" -f /usr/libexec/xdg-desktop-portal-gnome | awk -v s="$SH_PID" '$1 > s' | tail -n1)
	[ -n "$SESS_PID" ] || SESS_PID=$SH_PID
	SESS_BUS=$(tr '\0' '\n' < /proc/$SESS_PID/environ | sed -n 's/^DBUS_SESSION_BUS_ADDRESS=//p')
	SESS_RT=$(tr '\0' '\n' < /proc/$SESS_PID/environ | sed -n 's/^XDG_RUNTIME_DIR=//p')
	SESS_WL=$(tr '\0' '\n' < /proc/$SESS_PID/environ | sed -n 's/^WAYLAND_DISPLAY=//p')
	[ -n "$SESS_BUS" ]
}

# as_user CMD...: run as $PU inside the live session if there is one, else in a private bus
as_user() {
	if user_env; then
		sudo -u "$PU" env HOME="/home/$PU" DBUS_SESSION_BUS_ADDRESS="$SESS_BUS" XDG_RUNTIME_DIR="$SESS_RT" WAYLAND_DISPLAY="${SESS_WL:-wayland-0}" "$@"
	else
		sudo -u "$PU" env HOME="/home/$PU" dbus-run-session -- "$@"
	fi
}

# gset SCHEMA KEY VALUE: per-user gsettings (works with or without a logged-in session)
gset() {
	as_user gsettings set "$1" "$2" "$3"
	say "gsettings $1 $2 = $(as_user gsettings get "$1" "$2")"
}

# rc_on SERVICE: enable in the default runlevel (idempotent)
rc_on() { rc-update add "$1" default >/dev/null 2>&1 || true; }

# no_usb_signaller: it returns after apk installs and kills USB networking
no_usb_signaller() {
	rc-update del usb-signaller default >/dev/null 2>&1 && say "removed usb-signaller from default" || true
}

# enable_ext UUID: add a GNOME Shell extension to org.gnome.shell enabled-extensions (idempotent)
enable_ext() {
	cur=$(as_user gsettings get org.gnome.shell enabled-extensions)
	case "$cur" in
		*"'$1'"*) return 0 ;;
		"@as []"|"[]") new="['$1']" ;;
		*) new=$(printf '%s' "$cur" | sed "s/]\$/, '$1']/") ;;
	esac
	as_user gsettings set org.gnome.shell enabled-extensions "$new"
}
