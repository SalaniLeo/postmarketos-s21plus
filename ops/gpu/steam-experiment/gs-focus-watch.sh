#!/bin/sh
# Runs next to Steam inside the gamescope session. Steam does not always put a launched game's app id
# into GAMESCOPECTRL_BASELAYER_APPID, so gamescope keeps Steam's own window (app 769) focused while the game's
# window (listed in GAMESCOPE_FOCUSABLE_APPS) stays hidden. When a new app other than 769 appears, put it first
# in the base layer list; when it goes away, put 769 back. Log: focus.log
export DISPLAY=${DISPLAY:-:0}
cur=""
while :; do
	apps=$(xprop -root GAMESCOPE_FOCUSABLE_APPS 2>/dev/null | sed -n 's/.*= //p' | tr -d ',')
	new=""
	for a in $apps; do [ "$a" != 769 ] && new="$a" && break; done
	if [ "$new" != "$cur" ]; then
		if [ -n "$new" ]; then v="$new, 769"; else v="769"; fi
		xprop -root -f GAMESCOPECTRL_BASELAYER_APPID 32c -set GAMESCOPECTRL_BASELAYER_APPID "$v"
		echo "$(date +%T) apps=[$apps] baselayer=$v"
		cur=$new
	fi
	sleep 1
done
