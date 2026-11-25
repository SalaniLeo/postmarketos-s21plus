#!/bin/bash
# Installs the 80% charge limit UI: the t2s-batlimit CLI and the GNOME Quick
# Settings extension. The root service that writes the kernel knob is already
# packaged in device-samsung-t2s (t2s-batlimit.py/.initd/.confd).
set -eu
here=$(cd "$(dirname "$0")" && pwd); . "$here/../_lib/t2s-deploy.sh"
t2s_guard
t2s_confirm "install /usr/local/bin/t2s-batlimit and the t2s-batlimit@local GNOME extension for the desktop user"
t2s_push battery-limit "$here/t2s-batlimit" /usr/local/bin/t2s-batlimit 755
EXT=/home/user/.local/share/gnome-shell/extensions/t2s-batlimit@local
t2s_push battery-limit "$here/gnome-extension/extension.js" "$EXT/extension.js" 644
t2s_push battery-limit "$here/gnome-extension/metadata.json" "$EXT/metadata.json" 644
t2s_exec 'chown -R 10000:10000 /home/user/.local/share/gnome-shell/extensions/t2s-batlimit@local
u=user; pid=""
for p in $(pidof gnome-shell); do [ "$(stat -c %U /proc/$p 2>/dev/null)" = "$u" ] && { pid=$p; break; }; done
if [ -z "$pid" ]; then echo "no user gnome-shell: enable t2s-batlimit@local after logging in"; exit 0; fi
addr=$(tr "\0" "\n" < /proc/$pid/environ | grep "^DBUS_SESSION_BUS_ADDRESS=" | cut -d= -f2-)
[ -n "$addr" ] || { echo "no session bus: enable t2s-batlimit@local by hand"; exit 0; }
g() { sudo -u $u env DBUS_SESSION_BUS_ADDRESS="$addr" gsettings "$@"; }
q=$(printf "\047"); uuid=t2s-batlimit@local
cur=$(g get org.gnome.shell enabled-extensions)
case "$cur" in
	*"$q$uuid$q"*) echo "extension already enabled"; exit 0 ;;
	"@as []"|"[]") new="[$q$uuid$q]" ;;
	*) new=$(printf "%s" "$cur" | sed "s/]$/, $q$uuid$q]/") ;;
esac
g set org.gnome.shell enabled-extensions "$new"
echo "extension enabled for $u (loads on the next GNOME Shell start)"'
echo
echo "Test now:  t2s-batlimit on ; t2s-batlimit status ; t2s-batlimit off"
echo "The Quick Settings button appears after the GNOME session is restarted."
