#!/bin/bash
# Removes the CLI and extension installed by deploy.sh. Leaves the root
# t2s-batlimit service and the user's flag file untouched.
set -eu
here=$(cd "$(dirname "$0")" && pwd); . "$here/../_lib/t2s-deploy.sh"
t2s_guard
t2s_confirm "remove /usr/local/bin/t2s-batlimit and the t2s-batlimit@local extension"
t2s_exec 'u=user; pid=""
for p in $(pidof gnome-shell); do [ "$(stat -c %U /proc/$p 2>/dev/null)" = "$u" ] && { pid=$p; break; }; done
if [ -n "$pid" ]; then
	addr=$(tr "\0" "\n" < /proc/$pid/environ | grep "^DBUS_SESSION_BUS_ADDRESS=" | cut -d= -f2-)
	if [ -n "$addr" ]; then
		g() { sudo -u $u env DBUS_SESSION_BUS_ADDRESS="$addr" gsettings "$@"; }
		q=$(printf "\047"); uuid=t2s-batlimit@local
		cur=$(g get org.gnome.shell enabled-extensions)
		new=$(printf "%s" "$cur" | sed "s/$q$uuid$q, //; s/, $q$uuid$q//; s/\[$q$uuid$q\]/[]/")
		[ "$new" = "$cur" ] || g set org.gnome.shell enabled-extensions "$new"
	fi
fi
rmdir /home/user/.local/share/gnome-shell/extensions/t2s-batlimit@local 2>/dev/null || true'
t2s_rollback battery-limit
echo "Removed. The root t2s-batlimit service and /var/lib/t2s-batlimit are unchanged."
