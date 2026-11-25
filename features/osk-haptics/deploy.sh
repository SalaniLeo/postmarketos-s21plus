#!/bin/sh
# Installs the OSK haptics extension and enables it; loads at the next GNOME Shell start (re-login).
set -e
H=user@172.16.42.1
U=t2s-osk-haptics@local
D=$(cd "$(dirname "$0")" && pwd)
ssh $H "rm -rf /tmp/$U; mkdir /tmp/$U"
scp -q $D/gnome-extension/* $H:/tmp/$U/
ssh $H "sudo sh -c 'E=/home/user/.local/share/gnome-shell/extensions; mkdir -p \$E; rm -rf \$E/$U; cp -r /tmp/$U \$E/$U; chown -R 10000:10000 /home/user/.local/share/gnome-shell; sync'"
p=$(ssh $H 'pidof xdg-desktop-portal-gnome | cut -d" " -f1')
ssh $H "for v in XDG_RUNTIME_DIR DBUS_SESSION_BUS_ADDRESS WAYLAND_DISPLAY; do export \"\$(sudo tr '\\0' '\\n' < /proc/$p/environ | grep ^\$v=)\"; done
cur=\$(gsettings get org.gnome.shell enabled-extensions)
case \"\$cur\" in *$U*) ;; *) gsettings set org.gnome.shell enabled-extensions \"\$(printf %s \"\$cur\" | sed \"s/]\$/, '$U']/\")\" ;; esac
gsettings get org.gnome.shell enabled-extensions"
