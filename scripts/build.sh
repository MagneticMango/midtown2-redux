#!/bin/sh
# Build our Windows binaries (32-bit, no runtime DLL dependencies) into build/.
#   mm2fix.dll     the fixes
#   mm2launch.exe  starts the game with mm2fix.dll loaded
#   dinput.dll     alternative door: stand-in the game imports, which loads mm2fix.dll
# Run inside `nix develop`.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
CC=i686-w64-mingw32-gcc
CFLAGS="-O2 -g -Wall -Wextra -Wno-format-truncation -Wno-cast-function-type -Wno-missing-field-initializers -static -static-libgcc -fno-omit-frame-pointer"
mkdir -p "$ROOT/build"
# The version the DLL names in its first log line (scripts/version.sh: VERSION, plus the
# commit when this is not the tagged version)
VER=$("$ROOT/scripts/version.sh")
cd "$ROOT/src"
# Shaders of our renderer (src/vkr): GLSL -> SPIR-V, as C arrays the DLL carries.
mkdir -p "$ROOT/build/gen"
for sh in orig.vert orig.frag overlay.vert overlay.frag modern.vert modern.frag post.vert post.frag shadow.vert shadow.frag ao.frag refl.frag motion_cam.frag motion.vert motion.frag taa.frag bloom.frag mblur.frag; do
  name=$(echo "$sh" | tr . _)
  glslangValidator -V --quiet --vn "$name" -o "$ROOT/build/gen/$name.h" "vkr/shaders/$sh"
done
# the shaders that read the scene's depth once more, for a multisampled depth image
glslangValidator -V --quiet -DMSAA --vn ao_ms_frag -o "$ROOT/build/gen/ao_ms_frag.h" vkr/shaders/ao.frag
glslangValidator -V --quiet -DMSAA --vn refl_ms_frag -o "$ROOT/build/gen/refl_ms_frag.h" vkr/shaders/refl.frag
glslangValidator -V --quiet -DMSAA --vn motion_cam_ms_frag -o "$ROOT/build/gen/motion_cam_ms_frag.h" vkr/shaders/motion_cam.frag
glslangValidator -V --quiet -DMSAA --vn motion_ms_frag -o "$ROOT/build/gen/motion_ms_frag.h" vkr/shaders/motion.frag
glslangValidator -V --quiet -DMSAA --vn mblur_ms_frag -o "$ROOT/build/gen/mblur_ms_frag.h" vkr/shaders/mblur.frag
# the final pass split for the enhanced options' passes between (research 86)
glslangValidator -V --quiet -DCOMPOSE --vn post_compose_frag -o "$ROOT/build/gen/post_compose_frag.h" vkr/shaders/post.frag
glslangValidator -V --quiet -DCOMPOSE -DMSAA --vn post_compose_ms_frag -o "$ROOT/build/gen/post_compose_ms_frag.h" vkr/shaders/post.frag
glslangValidator -V --quiet -DFINAL --vn post_final_frag -o "$ROOT/build/gen/post_final_frag.h" vkr/shaders/post.frag
glslangValidator -V --quiet -DFINAL -DMSAA --vn post_final_ms_frag -o "$ROOT/build/gen/post_final_ms_frag.h" vkr/shaders/post.frag
# the bloom chain: halving (as it is) and the way back up (research 87)
glslangValidator -V --quiet -DUP --vn bloom_up_frag -o "$ROOT/build/gen/bloom_up_frag.h" vkr/shaders/bloom.frag
$CC $CFLAGS -DMM2FIX_VERSION="\"$VER\"" -I"$VULKAN_HEADERS" -I"$ROOT/build/gen" -shared -o "$ROOT/build/mm2fix.dll" core/*.c modules/*.c vkr/*.c mapgen/*.c -lgdi32 -Wl,--enable-stdcall-fixup
$CC $CFLAGS -mwindows -o "$ROOT/build/mm2launch.exe" launcher/launcher.c
$CC $CFLAGS -shared -o "$ROOT/build/dinput.dll" proxy/dinput.c proxy/dinput.def -Wl,--enable-stdcall-fixup
ls -la "$ROOT/build"
