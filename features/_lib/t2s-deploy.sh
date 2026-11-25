#!/bin/bash
# Shared helpers for features/*/deploy.sh and rollback.sh (runs on the LAPTOP, bash).
# Nothing here runs unless a deploy.sh/rollback.sh is executed by a human; nothing was ever run against the phone.
#
# Env:  PHONE   (default user@172.16.42.1)
#       T2S_LOCAL_ROOT=/some/dir  -> sandbox mode for laptop tests: no ssh, no sudo, all paths prefixed by that dir.
#       YES=1 -> skip the confirmation prompt.
# Remote snippets are POSIX sh / busybox ash and contain NO single quotes (they are wrapped in single quotes for ssh).
set -u
PHONE=${PHONE:-user@172.16.42.1}
T2S_LOCAL_ROOT=${T2S_LOCAL_ROOT:-}
STATE_DIR=/var/lib/t2s-features

# t2s_exec 'script' args...   -> runs the script as root on the phone ($1.. = args), stdin is passed through
t2s_exec() {
    local script=$1; shift
    if [ -n "$T2S_LOCAL_ROOT" ]; then
        ROOT="$T2S_LOCAL_ROOT" sh -c "$script" t2s "$@"
    else
        ssh -o BatchMode=yes -o ConnectTimeout=10 "$PHONE" "sudo sh -c '$script' t2s $(printf '%s ' "$@")"
    fi
}

t2s_guard() {  # refuse to deploy unless the phone is in a healthy GNOME Mobile session
    [ -n "$T2S_LOCAL_ROOT" ] && return 0
    ssh -o BatchMode=yes -o ConnectTimeout=10 "$PHONE" 'pidof gnome-shell >/dev/null' \
        || { echo "phone unreachable or GNOME Shell not running: not deploying" >&2; exit 1; }
}

t2s_confirm() {  # t2s_confirm "what will happen"
    echo "== $1"
    [ "${YES:-}" = 1 ] && return 0
    printf 'Proceed? [y/N] '; read -r a; [ "$a" = y ] || { echo aborted; exit 1; }
}

_PUSH_SH='
R=${ROOT:-}; feat=$1; dst=$2; mode=$3; S="$R/var/lib/t2s-features"
mkdir -p "$S/backup/$feat" "$R$(dirname "$dst")" || exit 1
b="$S/backup/$feat/$(echo "$dst" | tr / _)"
if [ -e "$R$dst" ] && [ ! -e "$b" ] && ! grep -qx "$dst" "$S/$feat.files" 2>/dev/null; then cp -p "$R$dst" "$b"; fi
grep -qx "$dst" "$S/$feat.files" 2>/dev/null || echo "$dst" >> "$S/$feat.files"
cat > "$R$dst.t2snew" && chmod "$mode" "$R$dst.t2snew" && mv "$R$dst.t2snew" "$R$dst" && sync
'
# t2s_push FEATURE LOCAL_FILE REMOTE_PATH MODE   -- backs up a pre-existing file once, records the path in the manifest
t2s_push() {
    local feat=$1 src=$2 dst=$3 mode=$4
    [ -f "$src" ] || { echo "missing $src" >&2; exit 1; }
    t2s_exec "$_PUSH_SH" "$feat" "$dst" "$mode" < "$src" || { echo "push failed: $dst" >&2; exit 1; }
    echo "  pushed $dst"
}

_ROLLBACK_SH='
R=${ROOT:-}; feat=$1; S="$R/var/lib/t2s-features"; m="$S/$feat.files"
[ -f "$m" ] || { echo "nothing recorded for $feat"; exit 0; }
while read -r f; do
  b="$S/backup/$feat/$(echo "$f" | tr / _)"
  if [ -e "$b" ]; then cp -p "$b" "$R$f" && echo "  restored $f"; else rm -f "$R$f" && echo "  removed $f"; fi
done < "$m"
rm -f "$m"; sync
'
# t2s_rollback FEATURE -- restores backups / removes every file recorded by t2s_push for that feature
t2s_rollback() { t2s_exec "$_ROLLBACK_SH" "$1" < /dev/null; }
