#!/bin/sh
# Build the patch kit: dist/mm2fix-<version>.zip. It holds only our own files (binaries
# built from src/, the installers, the settings file and a readme) and no game bytes.
# Run inside `nix develop`.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
VER=${1:-$(git -C "$ROOT" describe --tags --always --dirty)}
"$ROOT/scripts/build.sh" >/dev/null
OUT="$ROOT/dist/mm2fix-$VER"
rm -rf "$OUT" "$OUT.zip"
mkdir -p "$OUT"
cp "$ROOT/build/mm2fix.dll" "$ROOT/build/mm2launch.exe" "$OUT/"
cp "$ROOT/packaging/mm2fix.ini" "$ROOT/packaging/README.txt" "$ROOT/packaging/install.sh" "$ROOT/packaging/install.bat" "$OUT/"
# The glass masks corrected by hand (where the windows are, texture by texture; no colour
# of the game's in them: tools/maskpack.py). Made here when this machine has the
# corrections; a clone without them builds a kit without the file, and the DLL then goes
# by its rules alone.
if [ -f "$ROOT/work/maps/corrections.json" ] && [ -f "$ROOT/work/game/mm2tex.ar" ]; then
  uv run --no-project --with numpy "$ROOT/tools/maskpack.py" "$ROOT/work/game/mm2tex.ar" "$ROOT/work/maps" "$ROOT/build/mm2fix-masks.bin" >/dev/null
  cp "$ROOT/build/mm2fix-masks.bin" "$OUT/"
fi
# The same settings with the modern graphics switched on: borderless window, enlarged
# HUD, our renderer in its modern mode. To try it, copy it over mm2fix.ini.
awk '/^\[/ { sec = $0 }
     /^Enabled=0/ && (sec == "[display]" || sec == "[hud]" || sec == "[scene]" || sec == "[vkr]") { print "Enabled=1"; next }
     /^Modern=0/ && sec == "[vkr]" { print "Modern=1"; next }
     { print }' "$ROOT/packaging/mm2fix.ini" > "$OUT/mm2fix-modern.ini"
# Windows tools expect CRLF in .bat, .ini and .txt
for f in install.bat mm2fix.ini mm2fix-modern.ini README.txt; do sed -i 's/\r$//; s/$/\r/' "$OUT/$f"; done
i686-w64-mingw32-strip "$OUT/mm2fix.dll" "$OUT/mm2launch.exe"
(cd "$ROOT/dist" && 7z a -tzip -bso0 "mm2fix-$VER.zip" "mm2fix-$VER")
echo "$OUT.zip"
7z l "$OUT.zip" | tail -9
