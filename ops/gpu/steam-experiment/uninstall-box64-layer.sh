#!/bin/sh
# Inside the chroot as user: undo install-box64-layer.sh.
for O in "$HOME/.local/share/Steam/steamapps/common"/*/*.orig; do
	[ -f "$O" ] && mv "$O" "${O%.orig}" && echo "restored ${O%.orig}"
done
