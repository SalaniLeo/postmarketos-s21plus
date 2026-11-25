#!/bin/sh
# Inside the chroot as user: route Steam's compat layers to box64-run.sh.
# - FEX-Emu/fex-compat-tool (prepended to every x86 Linux game and to x86 Proton)
# - SteamLinuxRuntime*/_v2-entry-point (pressure-vessel containers, need user namespaces)
# Originals are kept as *.orig. Rerun after Steam installs or updates FEX or a runtime.
C="$HOME/.local/share/Steam/steamapps/common"
for F in "$C/FEX-Emu/fex-compat-tool" "$C"/SteamLinuxRuntime*/_v2-entry-point "$C"/SteamLinuxRuntime/scout-on-soldier-entry-point-v2; do
	[ -f "$F" ] || continue
	grep -q box64-run "$F" && continue
	mv "$F" "$F.orig"
	printf '#!/bin/sh\n# t2s: no FEX/pressure-vessel here, see ops/gpu/steam-experiment (original: %s.orig)\nexec "$HOME/box64-run.sh" "$@"\n' "$(basename "$F")" > "$F"
	chmod +x "$F"
	echo "patched $F"
done
