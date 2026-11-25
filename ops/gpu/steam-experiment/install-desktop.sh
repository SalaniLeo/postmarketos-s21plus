#!/bin/sh
# Host, as user: add "Steam" to the GNOME app grid (runs Steam in the chroot via steam-phone).
D=/home/user/steam-exp
chmod +x "$D/steam-phone" "$D/steam-phone-sync"
mkdir -p "$HOME/.local/share/applications" "$D/icons"
cp "$D/debian/home/user/.local/share/Steam/public/steam_tray_posix.png" "$D/icons/steam-phone.png"
cat > "$HOME/.local/share/applications/steam-phone.desktop" <<E
[Desktop Entry]
Name=Steam
Comment=Steam (native arm64 client in the Debian chroot)
Exec=$D/steam-phone %U
Icon=$D/icons/steam-phone.png
Terminal=false
Type=Application
Categories=Game;
MimeType=x-scheme-handler/steam;x-scheme-handler/steamlink;
E
update-desktop-database "$HOME/.local/share/applications" 2>/dev/null
"$D/steam-phone-sync"
echo installed
