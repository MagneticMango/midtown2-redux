#!/bin/sh
# The experiment behind `[vkr] LayerWalls` (research 64): the game draws many walls twice
# in one plane. Hypothesis: with the game's 16-bit depth buffer the later draw won, with
# our 32-bit one rounding noise decides pixel by pixel. At each place the car is put
# there, the game is paused, and the same standing frame is photographed with the
# layering off, off again (the control: how much two pictures of one frame differ by
# themselves) and on. Original look, so that no effect muddies it. Run inside `nix develop`.
#   scripts/depth-experiment.sh <name> ["x y z degrees" ...]   (default: the two places the owner marked)
#   VKR_DEPTH16=1: with a depth buffer of 16 bits ([vkr] TestDepth16=1)
# Output per place n: work/run/depth/<name>-<n>-off.png, -off2.png, -on.png, -diff.png and
# a line "place n: control <pixels> layering <pixels>" (pixels that differ clearly).
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
NAME=${1:-d32}; [ $# -gt 0 ] && shift
[ $# -eq 0 ] && set -- "-1077 7.5 -656 273" "-1054 8 -658 273"
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
trap '[ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini' EXIT
printf '[display]\nEnabled=1\n[hud]\nEnabled=1\n[pad]\nAutoSetup=0\n[scene]\nEnabled=1\n[warp]\nEnabled=1\n[vkr]\nEnabled=1\nModern=0\nLayerWalls=0\nTestDepth16=%s\n' "${VKR_DEPTH16:-0}" > work/mm2fix.ini
rm -f work/run/depth/game/mm2fix-graphics.ini
MM2_DISPLAY=gamescope MM2_GS_SIZE=1280x960 MM2_DESKTOP=off MM2_RUN_FOR=$(($# * 22 + 60)) MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh depth -nomovie >/dev/null 2>&1 &
sleep 5
MM2_SCALE=2 MM2_XOFF=0 scripts/enter-race.sh depth || exit 1
sleep 4
R=work/run/depth
differ() { magick compare -metric AE -fuzz 6% "$1" "$2" -compose src "${3:-null:}" 2>&1 | awk '{print $1 + 0}'; }
n=0
for place in "$@"; do
  n=$((n + 1))
  scripts/ctl.sh depth warp $place; sleep 5
  scripts/ctl.sh depth key Escape; sleep 2          # paused: the same frame is drawn again and again
  scripts/ctl.sh depth shot "$NAME-$n-off"; sleep 0.5
  scripts/ctl.sh depth shot "$NAME-$n-off2"
  scripts/ctl.sh depth layerwalls; sleep 1.5
  scripts/ctl.sh depth shot "$NAME-$n-on"
  scripts/ctl.sh depth layerwalls; sleep 1
  echo "place $n ($place): control $(differ $R/$NAME-$n-off.png $R/$NAME-$n-off2.png) layering $(differ $R/$NAME-$n-off.png $R/$NAME-$n-on.png $R/$NAME-$n-diff.png)" | tee -a "$R/$NAME.txt"
  scripts/ctl.sh depth key Escape; sleep 2
done
cp $R/game/mm2fix.status "$R/$NAME.status"
pkill -x midtown2.exe
wait
grep -a 'vkr: TEST\|walls in one plane\|depth format\|xception' $R/game/mm2fix.log | cut -c11-200 | sort | uniq -c
