#!/bin/sh
# Inside the chroot as user: seed ~/.local/share/Steam with Valve's native arm64 client
# (package bins_linuxarm64_linuxarm64 of manifest steam_client_linuxarm64). On first start
# the client's own updater downloads and installs the rest (~670 MB) and writes package/.
set -e
S=$HOME/.local/share/Steam
P=$HOME/pkg
mkdir -p "$S" "$P"
cd "$P"
wget -q -O manifest https://media.steampowered.com/client/steam_client_linuxarm64
for p in steam_linuxarm64 bins_linuxarm64_linuxarm64; do
  f=$(grep -A2 "\"$p\"" manifest | grep '"file"' | awk '{print $2}' | tr -d '"')
  [ -s "$p.zip" ] || wget -q -O "$p.zip" "https://media.steampowered.com/client/$f"
  # entries use backslash separators; unzip keeps them literally
  python3 -I -c '
import sys, zipfile, os
z = zipfile.ZipFile(sys.argv[1])
for i in z.infolist():
    n = i.filename.replace("\\", "/")
    d = os.path.join(sys.argv[2], n)
    if n.endswith("/"):
        os.makedirs(d, exist_ok=True); continue
    os.makedirs(os.path.dirname(d), exist_ok=True)
    with open(d, "wb") as f: f.write(z.read(i))
    with open(d, "rb") as f: elf = f.read(4) == b"\x7fELF"
    os.chmod(d, 0o755 if elf or n.endswith(".sh") else 0o644)
' "$P/$p.zip" "$S"
  echo "$p $(stat -c %s "$p.zip")"
done
du -sh "$S"
