#!/bin/sh
# Install mm2fix into a Midtown Madness 2 folder. Adds files; changes none of the game's.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
GAME=${1:?usage: install.sh "/path/to/Midtown Madness 2"}
EXE_SHA=4f24cf2d1ee4f883fc005f875ca0226653a74a8cbef00a871cd1acf7d5174eb0
EXE=$(find "$GAME" -maxdepth 1 -iname midtown2.exe | head -1)
[ -n "$EXE" ] || { echo "no midtown2.exe in $GAME" >&2; exit 1; }
have=$(sha256sum "$EXE" | cut -d' ' -f1)
[ "$have" = "$EXE_SHA" ] || { echo "midtown2.exe is not the supported build 3393 (RIP version). Nothing installed." >&2; exit 1; }
cp "$HERE/mm2fix.dll" "$HERE/mm2launch.exe" "$GAME/"
[ -f "$HERE/mm2fix-masks.bin" ] && cp "$HERE/mm2fix-masks.bin" "$GAME/"
[ -f "$GAME/mm2fix.ini" ] || cp "$HERE/mm2fix.ini" "$GAME/"
echo "installed. Start the game with: wine mm2launch.exe   (in $GAME)"
