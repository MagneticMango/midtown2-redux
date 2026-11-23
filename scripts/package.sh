#!/bin/sh
# Build the patch kit: dist/mm2fix-<version>.zip. It holds our own files (binaries built
# from src/, the installers, the settings file, a readme, the licence) and one file worked
# out from the game's pictures: packaging/mm2fix-masks.bin, the glass masks corrected by
# hand (texture names and, per pixel, glass or not; no colour of the game's). The owner
# decided on 2026-11-23 that it ships and is committed. No other game bytes.
# Everything comes from the repository: a fresh clone builds the same kit.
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
# The glass masks: the committed file. (After a round of corrections it is made anew with
# tools/maskpack.py <archive> <maps folder> packaging/mm2fix-masks.bin, and committed.)
cp "$ROOT/packaging/mm2fix-masks.bin" "$OUT/"
cp "$ROOT/LICENSE" "$OUT/LICENSE.txt"
# The same settings with the modern graphics switched on: borderless window, enlarged
# HUD, our renderer in its modern mode. To try it, copy it over mm2fix.ini.
awk '/^\[/ { sec = $0 }
     /^Enabled=0/ && (sec == "[display]" || sec == "[hud]" || sec == "[scene]" || sec == "[vkr]") { print "Enabled=1"; next }
     /^Modern=0/ && sec == "[vkr]" { print "Modern=1"; next }
     { print }' "$ROOT/packaging/mm2fix.ini" > "$OUT/mm2fix-modern.ini"
# Windows tools expect CRLF in .bat, .ini and .txt
for f in install.bat mm2fix.ini mm2fix-modern.ini README.txt LICENSE.txt; do sed -i 's/\r$//; s/$/\r/' "$OUT/$f"; done
i686-w64-mingw32-strip "$OUT/mm2fix.dll" "$OUT/mm2launch.exe"
(cd "$ROOT/dist" && 7z a -tzip -bso0 "mm2fix-$VER.zip" "mm2fix-$VER")
echo "$OUT.zip"
7z l "$OUT.zip" | tail -9
