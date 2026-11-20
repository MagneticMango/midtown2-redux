#!/bin/sh
# Build our Windows binaries (32-bit, no runtime DLL dependencies) into build/.
#   mm2fix.dll     the fixes
#   mm2launch.exe  starts the game with mm2fix.dll loaded
#   dinput.dll     alternative door: stand-in the game imports, which loads mm2fix.dll
# Run inside `nix develop`.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
CC=i686-w64-mingw32-gcc
CFLAGS="-O2 -g -Wall -Wextra -Wno-format-truncation -Wno-cast-function-type -static -static-libgcc -fno-omit-frame-pointer"
mkdir -p "$ROOT/build"
cd "$ROOT/src"
$CC $CFLAGS -shared -o "$ROOT/build/mm2fix.dll" core/main.c modules/*.c -Wl,--enable-stdcall-fixup
$CC $CFLAGS -mwindows -o "$ROOT/build/mm2launch.exe" launcher/launcher.c
$CC $CFLAGS -shared -o "$ROOT/build/dinput.dll" proxy/dinput.c proxy/dinput.def -Wl,--enable-stdcall-fixup
ls -la "$ROOT/build"
