#!/bin/sh
# The shipped settings with the whole modern look switched on: prints mm2fix-modern.ini.
#   scripts/modern-ini.sh packaging/mm2fix.ini > mm2fix-modern.ini
# Only switches change: Modern and every part of the look in [vkr]. The strengths are
# the shipped ones.
set -eu
awk '/^\[/ { sec = $0 }
     sec == "[vkr]" && /^(Modern|Shadows|AmbientOcclusion|Reflections|Lights|Headlights|Detail|Ground|Plants)=0/ { sub(/=0.*/, "=1"); print; next }
     { print }' "${1:?usage: modern-ini.sh <mm2fix.ini>}"
