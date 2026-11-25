#!/bin/sh
# deploy.sh (laptop): install the Auto brightness and Battery protection (80% charge limit) quick-settings extensions
# plus the t2s-batlimit CLI, and enable them for the desktop user. They load at the next GNOME Shell start (re-login).
set -e
H=user@172.16.42.1
F=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p $T/x/t2s-autobrightness@local $T/x/t2s-batlimit@local
cp $F/autobrightness-toggle/gnome-extension/* $T/x/t2s-autobrightness@local/
cp $F/battery-limit/gnome-extension/* $T/x/t2s-batlimit@local/
cp $F/battery-limit/t2s-batlimit $T/x/t2s-batlimit
tar -C $T -cf - x | ssh $H 'rm -rf /tmp/x; tar -C /tmp -xf -'
ssh $H 'sudo sh -s' <<'REMOTE'
set -e
install -m 755 /tmp/x/t2s-batlimit /usr/local/bin/t2s-batlimit
E=/home/user/.local/share/gnome-shell/extensions
mkdir -p $E
for u in t2s-autobrightness@local t2s-batlimit@local; do rm -rf $E/$u; cp -r /tmp/x/$u $E/$u; done
chown -R 10000:10000 /home/user/.local/share/gnome-shell
sync; ls $E
REMOTE
ssh $H 'export $(cat /tmp/sess.env | xargs); q=$(printf "\047"); cur=$(gsettings get org.gnome.shell enabled-extensions); new=$cur
for uuid in t2s-autobrightness@local t2s-batlimit@local; do case "$new" in *"$q$uuid$q"*) ;; "@as []"|"[]") new="[$q$uuid$q]" ;; *) new=$(printf "%s" "$new" | sed "s/]$/, $q$uuid$q]/") ;; esac; done
gsettings set org.gnome.shell enabled-extensions "$new"; gsettings get org.gnome.shell enabled-extensions; sync'
