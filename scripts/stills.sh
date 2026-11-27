#!/bin/sh
# The comparison stills at the owner's mark on the Golden Gate bridge (2026-11-27).
cd "$(dirname "$0")/.."
for v in light content; do
  STILL_EXPOSURE=-0.5 STILL_SKY=0.10 STILL_LOOK="AgX - Punchy" STILL_SAMPLES=128 nix develop .#gfx -c \
    blender -b --python-exit-code 1 -P tools/render_stills.py -- work/report/ggb/mm2fix.mark1.frame work/stills/names.json work/stills/final $v 2>&1 | grep -E 'STILLS|Error|Traceback'
  uv run --no-project --with numpy --with pillow tools/stills_post.py work/stills/final/$v.png work/stills/final/$v-distance.png work/stills/final/$v-hazed.png 0.0004
done
