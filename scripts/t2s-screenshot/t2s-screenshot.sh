#!/bin/sh
# t2s-screenshot - take a screenshot of the GNOME Mobile screen with grim
#   t2s-screenshot [-q] [FILE]
# Default FILE: ~/Pictures/Screenshots/Screenshot from YYYY-MM-DD HH-MM-SS.png
# -q: no notification. Exit: 0 ok, 2 screen is off (nothing to capture), 1 failure.
#
# Works from a GNOME terminal, over ssh, or from the root key daemon
# (t2s-screenshot-keys, which runs it as the desktop user). The Wayland and D-Bus
# environment is taken from the running session when the caller has none.
#
# Why grim and not a shell D-Bus screenshot method: on this port a failed capture
# (e.g. one taken while the screen was blanked) could leave the shell's screenshot
# state stuck and refuse all later ones until restart. grim has no such state.

quiet=0
[ "$1" = "-q" ] && { quiet=1; shift; }

export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
export WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-wayland-0}"
if [ -z "$DBUS_SESSION_BUS_ADDRESS" ]; then
	# the session bus is a dbus-run-session socket in /tmp: copy it from the
	# user's gnome-shell (also works over ssh, where the env is not inherited)
	uid=$(id -u)
	for p in $(pidof gnome-shell 2>/dev/null); do
		[ "$(stat -c %u /proc/$p 2>/dev/null)" = "$uid" ] || continue
		a=$(tr '\0' '\n' < "/proc/$p/environ" 2>/dev/null | sed -n 's/^DBUS_SESSION_BUS_ADDRESS=//p')
		[ -n "$a" ] && { export DBUS_SESSION_BUS_ADDRESS="$a"; break; }
	done
fi

# A blanked screen (Mutter PowerSaveMode != 0) disables the output, and then
# the compositor cannot be captured at all ("no supported format found").
ps=$(gdbus call --session -d org.gnome.Mutter.DisplayConfig -o /org/gnome/Mutter/DisplayConfig \
	-m org.freedesktop.DBus.Properties.Get org.gnome.Mutter.DisplayConfig PowerSaveMode 2>/dev/null)
case "$ps" in
	*"<0>"*|"") ;;	# on (or unknown: just try)
	*) echo "t2s-screenshot: screen is off" >&2; exit 2 ;;
esac

dir="${XDG_PICTURES_DIR:-$HOME/Pictures}/Screenshots"
file="$1"
if [ -z "$file" ]; then
	mkdir -p "$dir" || exit 1
	file="$dir/Screenshot from $(date '+%Y-%m-%d %H-%M-%S').png"
fi

tmp="$file.part"
if ! grim -l 3 "$tmp" 2>/dev/null || [ ! -s "$tmp" ]; then
	rm -f "$tmp"
	echo "t2s-screenshot: grim failed" >&2
	exit 1
fi
mv "$tmp" "$file" || exit 1
echo "$file"

if [ "$quiet" = 0 ]; then
	notify-send -a Screenshot -i camera-photo-symbolic \
		-h "string:image-path:file://$file" \
		"Screenshot saved" "${file##*/}" 2>/dev/null
fi
exit 0
