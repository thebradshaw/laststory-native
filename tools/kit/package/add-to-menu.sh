#!/bin/sh
# Puts The Last Story in your desktop's program menu, for the folder this file is in.
# Run it again after moving the folder. To take the entry out: ./add-to-menu.sh remove
here=$(cd "$(dirname "$0")" && pwd)
entry="${XDG_DATA_HOME:-$HOME/.local/share}/applications/laststory-native.desktop"
if [ "$1" = remove ]; then
  rm -f "$entry"
  echo "Removed from the menu."
  exit
fi
mkdir -p "$(dirname "$entry")"
# inside quotes, Exec wants \ before " ` $ and \, and the file format doubles each \; a % is written twice
quoted=$(printf '%s' "$here/The Last Story Launcher" | sed 's/[\\"`$]/\\&/g; s/\\/\\\\/g; s/%/%%/g')
plain=$(printf '%s' "$here" | sed 's/\\/\\\\/g')
cat > "$entry" <<END
[Desktop Entry]
Type=Application
Name=The Last Story
Comment=Unofficial native port: play and settings
Exec="$quoted"
Path=$plain
Icon=$plain/icon.png
Categories=Game;
StartupWMClass=laststory-native
END
echo "The Last Story is in your program menu now (under Games)."
