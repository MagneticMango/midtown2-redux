#!/bin/sh
# Unpack the RIP download into work/game (the pristine tree every test run copies from).
# The RIP zip is the only supported input; it is verified by hash before use.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
ZIP="$ROOT/source/MidtownMadness2/Midtown-Madness-2_Win_EN_RIP-Version.zip"
ZIP_SHA=9c4f90737828061b34829e927390f87ecb96197c48e4a1326d49ed9966259b7c
EXE_SHA=4f24cf2d1ee4f883fc005f875ca0226653a74a8cbef00a871cd1acf7d5174eb0

[ -f "$ZIP" ] || { echo "missing $ZIP (see README: Getting the game files)" >&2; exit 1; }
# The site may repack the zip, so its hash only warns; the exe hash below is the real gate.
echo "$ZIP_SHA  $ZIP" | sha256sum -c - >/dev/null 2>&1 || echo "warning: zip differs from the known download, checking contents" >&2

TMP="$ROOT/work/extract/rip"
rm -rf "$TMP" "$ROOT/work/game"
mkdir -p "$TMP"
7z x -y -o"$TMP" "$ZIP" >/dev/null
mv "$TMP/Midtown Madness 2 RIP" "$ROOT/work/game"
rmdir "$TMP"
echo "$EXE_SHA  $ROOT/work/game/midtown2.exe" | sha256sum -c - >/dev/null || { echo "midtown2.exe is not the supported build 3393 exe" >&2; exit 1; }
echo "unpacked to work/game (midtown2.exe build 3393 verified)"
