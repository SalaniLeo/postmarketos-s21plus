# phone/phase4.sh: polkit fix. polkitd started as root drops privileges with setreuid() and becomes
# non-dumpable; on kernel 5.4 /proc/self/fdinfo is then unreadable and every pidfd lookup fails
# ("Process not found"). Start it directly as polkitd. No rule or policy files are changed.
. /tmp/t2s-bundle/phone/lib.sh
ins 644 $F/polkit/org.freedesktop.PolicyKit1.service /usr/local/share/dbus-1/system-services/org.freedesktop.PolicyKit1.service
ins 644 $F/polkit/polkit.confd /etc/conf.d/polkit
# a polkitd still running as root is replaced: D-Bus re-activates it as polkitd on the next request
if pgrep -u root -x polkitd >/dev/null; then pkill -u root -x polkitd; say "stopped root polkitd"; fi
sleep 1
pkcheck --action-id org.freedesktop.policykit.exec --process $$ >/tmp/t2s-pk.txt 2>&1 || true
cat /tmp/t2s-pk.txt
grep -q 'Process not found' /tmp/t2s-pk.txt && die "polkit still reports Process not found"
ps -o user,args | grep '[p]olkitd' || true
say "phase4 done"
