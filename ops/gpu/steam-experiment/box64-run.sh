#!/bin/sh
# Runs Steam game commands with box64 instead of FEX + pressure-vessel (unusable on this kernel:
# 39-bit VA, no user namespaces). Called as Steam's fex-compat-tool (install-box64-layer.sh) or
# as a launch option (box64-run.sh %command%). Runs what follows the last "--" directly:
# x86 ELFs go to box64 through binfmt, Proton runs natively (python3) with its wine under box64.
# Windows games use the system Vulkan driver through DXVK when installed.
# T2S_DXVK=0 retains the WineD3D compatibility path.
LOG=$HOME/box64-run.log
echo "$(date +%T) argv: $*" >> "$LOG"
n=0; last=0
for a in "$@"; do n=$((n+1)); [ "$a" = "--" ] && last=$n; done
shift $last
mkdir -p "$HOME/.steam/sdk64" "$HOME/.steam/sdk32"
ln -sf "$HOME/.local/share/Steam/linux64/steamclient.so" "$HOME/.steam/sdk64/steamclient.so"
[ -e "$HOME/.local/share/Steam/linux32/steamclient.so" ] && ln -sf "$HOME/.local/share/Steam/linux32/steamclient.so" "$HOME/.steam/sdk32/steamclient.so"
export MESA_GL_VERSION_OVERRIDE=${MESA_GL_VERSION_OVERRIDE:-3.3} MESA_GLSL_VERSION_OVERRIDE=${MESA_GLSL_VERSION_OVERRIDE:-330}
# Steam overlay: keep only the arm64 gameoverlayrenderer.so (native wine of Proton ARM64; box64's native GL).
# The x86 ones cannot load into an arm64 process. T2S_OVERLAY=0 drops it.
pre=
if [ "${T2S_OVERLAY:-1}" = 1 ]; then
	IFS=:; for l in ${LD_PRELOAD-}; do
		[ -f "$l" ] && [ "$(od -An -tx1 -j18 -N2 "$l" | tr -d ' ')" = b700 ] && pre=${pre:+$pre:}$l
	done; unset IFS
fi
if [ -n "$pre" ]; then export LD_PRELOAD="$pre"; else unset LD_PRELOAD; fi
echo "$(date +%T) LD_PRELOAD=${LD_PRELOAD-}" >> "$LOG"
case "$1" in
*/proton)
	dxvk=${T2S_DXVK:-auto}
	if [ "$dxvk" = auto ]; then
		dxvk=0
		if [ -r "$HOME/.local/lib/t2s-d3d11/env.sh" ]; then
			dxvk=1
		fi
	fi
	if [ "$dxvk" = 1 ]; then
		if [ -r "$HOME/.local/lib/t2s-d3d11/env.sh" ]; then
			. "$HOME/.local/lib/t2s-d3d11/env.sh" || exit 1
		else
			printf '%s\n' 't2s-d3d11: install the Debian D3D11 runtime first' >&2
			exit 1
		fi
	else
		export PROTON_USE_WINED3D=1
	fi
	export WINEDEBUG=${WINEDEBUG:--all}
	echo "$(date +%T) exec: python3 $*" >> "$LOG"
	exec python3 "$@" 2>> "$LOG" ;;
esac
echo "$(date +%T) exec: $*" >> "$LOG"
cd "$(dirname "$1")"
exec "$@" 2>> "$LOG"
