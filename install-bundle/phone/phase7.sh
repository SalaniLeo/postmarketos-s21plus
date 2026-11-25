# phone/phase7.sh: audio brought up SILENT. Plays nothing. Event sounds off first, then the guarded
# DSP bring-up, then every PulseAudio sink muted at volume 0. Needs the user logged in on the phone.
. /tmp/t2s-bundle/phone/lib.sh
user_env || die "log in to GNOME on the phone first (PulseAudio runs in the user session)"
PA() { sudo -u "$PU" env HOME="/home/$PU" XDG_RUNTIME_DIR="$SESS_RT" "$@"; }
mute_all() {
	for s in $(PA pactl list short sinks 2>/dev/null | cut -f2); do
		PA pactl set-sink-mute "$s" 1; PA pactl set-sink-volume "$s" 0%
	done
}
# 1. silence before bring-up
gset org.gnome.desktop.sound event-sounds false
gset org.gnome.desktop.sound input-feedback-sounds false
grep -q '^event-sounds=false' /etc/dconf/db/gdm.d/00-t2s || ins 644 $F/gdm/00-t2s /etc/dconf/db/gdm.d/00-t2s
dconf update
mute_all
# 2. sink name "Speakers" (Pulse description + UCM Comment)
ins 644 $F/audio/50-t2s-audio.pa /etc/pulse/default.pa.d/50-t2s-audio.pa
ins 644 $F/audio/HiFi.conf /usr/share/alsa/ucm2/Samsung/t2s/HiFi.conf
# 3. guarded bring-up (t2s-audio: inprogress marker, disables itself if a run does not survive 300 s)
ST=/var/lib/t2s-audio
ls $ST/failed-* >/dev/null 2>&1 && die "an earlier audio bring-up failed ($ST/failed-*): review before retrying"
[ -e $ST/inprogress ] && die "$ST/inprogress exists: a bring-up is running or crashed; wait 300 s or review"
sed -i 's/^T2S_AUDIO=.*/T2S_AUDIO=yes/' /etc/conf.d/t2s-audio
sync
if grep -q UnboundPrince /proc/asound/cards; then
	say "sound card already registered"
else
	rc-service t2s-audio restart
fi
SINK=alsa_output.platform-sound.HiFi__Speaker__sink
for i in $(seq 1 90); do
	mute_all
	PA pactl list short sinks 2>/dev/null | grep -q "$SINK" && break
	sleep 2
done
PA pactl list short sinks | grep -q "$SINK" || die "speaker sink did not appear (dmesg | grep t2s-audio)"
PA pacmd update-sink-proplist $SINK device.description=Speakers || true
mute_all
PA pactl list sinks | grep -E 'Name:|Description:|Mute:|Volume: front' || true
say "phase7 done: audio is up and MUTED at 0%. The guard clears $ST/inprogress after 300 s."
say "to unmute later (in the phone session): pactl set-sink-mute @DEFAULT_SINK@ 0; pactl set-sink-volume @DEFAULT_SINK@ 40%"
say "  never exceed raw 817 (0 dB) on the amps; event sounds: gsettings set org.gnome.desktop.sound event-sounds true"
