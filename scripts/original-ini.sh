#!/bin/sh
# The shipped settings with the modern look, every part of it and every Enhanced option
# switched off (the game looks as it always did, through our renderer): prints
# mm2fix-original.ini.
#   scripts/original-ini.sh packaging/mm2fix.ini > mm2fix-original.ini
# Only switches change: Modern, every part of the look and every Enhanced option in [vkr]
# (the F9 menu's second column; the static level checks the list is complete). The strengths are
# the shipped ones, so a part switched on in the menu shows something.
set -eu
awk '/^\[/ { sec = $0 }
     sec == "[vkr]" && /^(Modern|Shadows|AmbientOcclusion|Reflections|Lights|Headlights|Detail|Ground|Plants|Taa|MotionBlur|Bloom|AutoExposure|Sky|Fog|Volumetric|Flare|Materials)=1/ { sub(/=1.*/, "=0"); print; next }
     { print }' "${1:?usage: original-ini.sh <mm2fix.ini>}"
