#!/bin/sh
# deploy-fresh.sh (laptop): install the S21+ flashlight on a fresh system: LED adapter module + guarded OpenRC service,
# t2s-torch CLI, app entry, and the t2s-flashlight@local Quick Settings extension (loads at the next GNOME Shell start).
# The module is built for this exact kernel family (vermagic 5.4.302-ProtonPlus-v6.1.0); the service refuses a mismatch.
set -e
H=user@172.16.42.1
F=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p $T/t/ext
cp $F/led-adapter/t2s_torch.ko $F/t2s-torch $F/t2s-torch.desktop $F/t2s-torch.initd $T/t/
cp $F/gnome-extension/* $T/t/ext/
tar -C $T -cf - t | ssh $H 'rm -rf /tmp/t; tar -C /tmp -xf -'
ssh $H 'sudo sh -s' <<'REMOTE'
set -e
install -D -m 644 /tmp/t/t2s_torch.ko /usr/lib/t2s-torch/t2s_torch.ko
install -m 755 /tmp/t/t2s-torch /usr/local/bin/t2s-torch
install -m 755 /tmp/t/t2s-torch.initd /etc/init.d/t2s-torch
A=/home/user/.local/share/applications; E=/home/user/.local/share/gnome-shell/extensions/t2s-flashlight@local
mkdir -p $A $E
install -m 644 /tmp/t/t2s-torch.desktop $A/t2s-torch.desktop
cp /tmp/t/ext/* $E/
chown -R 10000:10000 /home/user/.local/share/applications /home/user/.local/share/gnome-shell
sync; echo files-installed
REMOTE
ssh $H 'export $(cat /tmp/sess.env | xargs); q=$(printf "\047"); uuid=t2s-flashlight@local; cur=$(gsettings get org.gnome.shell enabled-extensions)
case "$cur" in *"$q$uuid$q"*) ;; "@as []"|"[]") cur="[$q$uuid$q]" ;; *) cur=$(printf "%s" "$cur" | sed "s/]$/, $q$uuid$q]/") ;; esac
gsettings set org.gnome.shell enabled-extensions "$cur"; gsettings get org.gnome.shell enabled-extensions; sync'
