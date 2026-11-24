#!/bin/sh
# The shipped settings with the modern look and every part of it switched off (the game
# looks as it always did, through our renderer): prints mm2fix-original.ini.
#   scripts/original-ini.sh packaging/mm2fix.ini > mm2fix-original.ini
# Only switches change: Modern and every part of the look in [vkr]. The strengths are
# the shipped ones, so a part switched on in the menu shows something.
set -eu
awk '/^\[/ { sec = $0 }
     sec == "[vkr]" && /^(Modern|Shadows|AmbientOcclusion|Reflections|Lights|Headlights|Detail|Ground|Plants)=1/ { sub(/=1.*/, "=0"); print; next }
     { print }' "${1:?usage: original-ini.sh <mm2fix.ini>}"
