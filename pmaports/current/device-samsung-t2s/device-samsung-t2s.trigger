#!/bin/sh
# Re-add the Mali-G78 to Mesa's model table after packages change /usr/lib
# (for example a Mesa upgrade). Quiet unless it changes something.
[ -x /usr/libexec/t2s-mesa-g78 ] && /usr/libexec/t2s-mesa-g78 --quiet
exit 0
