#!/bin/sh
# Daily-use soak: GTK4 apps on GSK_RENDERER=vulkan, Zink GL apps, vkcube/vkmark (FIFO), each under guarded-run.sh
# (60 C guard, SIGINT/SIGTERM only). After every step: gnome-shell must answer on D-Bus within 5 s and must not sit
# in a syncobj wait (gnome-shell, or the headless mutter of headless-session.sh with WL=wayland-t2s); any panfrost fault/timeout in dmesg stops the soak.
# ICD= selects the driver (default /tmp/vk/dev/icd.json). STEPS= limits the run to matching step names.
# Log: logs/<date>-soak/soak.log
D=$(cd "$(dirname "$0")" && pwd)
L=${LOG:-$D/../logs/$(date +%F)-soak}; mkdir -p "$L"
export ICD=${ICD:-/tmp/vk/dev/icd.json}
G='env GSK_RENDERER=vulkan GSK_DEBUG=renderer'
Z='env MESA_LOADER_DRIVER_OVERRIDE=zink vblank_mode=1'
check() {
  ssh user@172.16.42.1 's=$(pgrep -u user -x gnome-shell || pgrep -u user -nx mutter)
    export DBUS_SESSION_BUS_ADDRESS=$(tr "\0" "\n" < /proc/$s/environ | sed -n "s/^DBUS_SESSION_BUS_ADDRESS=//p") w=$(cat /proc/$s/wchan)
    timeout 5 gdbus introspect --session --dest org.gnome.Mutter.DisplayConfig --object-path /org/gnome/Mutter/DisplayConfig > /dev/null && r=ok || r=NO_ANSWER
    echo "compositor=$r wchan=$w G3D=$(cat /sys/class/thermal/thermal_zone3/temp)"
    sudo dmesg | grep -i -E "panfrost.*(fault|timeout)|js fault|gpu sched timeout" | head -3'
}
step() {
  name=$1; secs=$2; shift 2
  [ -n "$STEPS" ] && ! echo "$name" | grep -q -E "$STEPS" && return 0
  echo "== $(date +%T) $name ($secs s): $*"
  "$D/guarded-run.sh" "$secs" "$@" | grep -v -i renderer | tail -6
  ssh user@172.16.42.1 'grep -m1 -i "using renderer" /tmp/vk/guarded.log'
  # cool down below 45 C before the next step
  ssh user@172.16.42.1 'while [ $(cat /sys/class/thermal/thermal_zone3/temp) -ge 45000 ]; do sleep 5; done'
  c=$(check); echo "$c"
  echo "$c" | grep -q -E "fault|timeout|NO_ANSWER|syncobj" && { echo "SOAK STOPPED after $name"; exit 1; }
}
{
echo "soak start $(date) ICD=$ICD"
ssh user@172.16.42.1 "sha256sum \$(sed -n 's/.*library_path\": *\"\([^\"]*\)\".*/\1/p' $ICD)"
check
step wf        300 $G gtk4-widget-factory
step fishbowl  300 $G gtk4-demo --run fishbowl
step clocks    180 $G gtk4-demo --run listview_clocks
step iconscroll 180 $G gtk4-demo --run iconscroll
step badapple  180 $G gtk4-demo --run badapple
step blend     120 $G gtk4-demo --run css_blendmodes
step shadows   120 $G gtk4-demo --run css_shadows
step pathwalk  120 $G gtk4-demo --run path_walk
step glarea    120 $G gtk4-demo --run gears
step shadertoy 120 $G gtk4-demo --run shadertoy
step animated  120 $G gtk4-demo --run paintable_animated
step textscroll 120 $G gtk4-demo --run textscroll
step kgx       240 $G kgx -- sh -c "'while :; do ls -lR /usr/share/doc /usr/include; done'"
step nautilus  240 $G nautilus /usr/share/icons/Adwaita/scalable
step zgears    300 $Z es2gears_wayland
step zglmark   300 $Z glmark2-es2-wayland --size 720x1200
step vkcube    600 vkcube --wsi wayland
step vkcubepp  300 vkcubepp --wsi wayland
step vkmark    600 vkmark --winsys wayland -p fifo --size 720x1200
step wf2       300 $G gtk4-widget-factory
echo "soak end $(date)"
} 2>&1 | tee "$L/soak.log"
