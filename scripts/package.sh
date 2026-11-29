#!/bin/sh
# Build the patch kit: dist/mm2fix-<version>.zip (version: scripts/version.sh). It holds
# our own files (binaries built from src/, the installers, the settings file, a readme,
# the licence) and one file worked out from the game's pictures:
# packaging/mm2fix-masks.bin, the glass masks corrected by hand (texture names and, per
# pixel, glass or not; no colour of the game's). The owner decided on 2026-11-23 that it
# ships and is committed. No other game bytes.
# Everything comes from the repository: a fresh clone builds the same kit.
# Run inside `nix develop`.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
# The kit's version (scripts/version.sh): the DLL names it in its log, README.txt in its
# first line. The argument, if given, only names the folder and zip (the tests use "testkit").
REL=$("$ROOT/scripts/version.sh")
VER=${1:-$REL}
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
# The same settings with the modern look and every part of it switched off. To try it, copy it
# over mm2fix.ini.
"$ROOT/scripts/original-ini.sh" "$ROOT/packaging/mm2fix.ini" > "$OUT/mm2fix-original.ini"
sed -i "1s/^mm2fix for /mm2fix $REL for /" "$OUT/README.txt"
# Windows tools expect CRLF in .bat, .ini and .txt
for f in install.bat mm2fix.ini mm2fix-original.ini README.txt LICENSE.txt; do sed -i 's/\r$//; s/$/\r/' "$OUT/$f"; done
i686-w64-mingw32-strip "$OUT/mm2fix.dll" "$OUT/mm2launch.exe"
(cd "$ROOT/dist" && 7z a -tzip -bso0 "mm2fix-$VER.zip" "mm2fix-$VER")
echo "$OUT.zip"
7z l "$OUT.zip" | tail -9
