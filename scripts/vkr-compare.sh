#!/bin/sh
# Same frame through both renderers: start a race, drive on for a few seconds, pause, take
# a screenshot with the experimental renderer and one with the game's own, and mark
# where they differ. Run inside `nix develop`.
#   scripts/vkr-compare.sh [seconds to drive before pausing, default 6] [name, default cmp]
# Output: work/run/vkr/<name>-vkr.png, <name>-game.png, <name>-diff.png (differences in red);
# with VKR_MODERN=1 also <name>-modern.png (the renderer's modern mode, without its sun
# shadows so that it can be held against the original; VKR_SHADOWS=1 keeps them). VKR_KEY: a key to
# press before pausing (Tab shows the map).
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
WAIT=${1:-6}; NAME=${2:-cmp}
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
trap '[ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini' EXIT
printf '[display]\nEnabled=1\n[hud]\nEnabled=1\n[pad]\nAutoSetup=0\n[d3dtrace]\nEnabled=1\n[vkr]\nEnabled=1\nVerify=120\nShadows=%s\nAmbientOcclusion=%s\nReflections=%s\nLights=%s\nDetail=%s\nWind=0\nPlantDetail=0\nJoints=0\nTyreWear=0\nRelief=0\n%s\n' "${VKR_SHADOWS:-0}" "${VKR_SHADOWS:-0}" "${VKR_SHADOWS:-0}" "${VKR_SHADOWS:-0}" "${VKR_SHADOWS:-0}" "${VKR_INI:-}" > work/mm2fix.ini
SIZE=${MM2_GS_SIZE:-1280x960}
SCALE=$(awk -v s="$SIZE" 'BEGIN { split(s, a, "x"); print a[2] / 480 }')
XOFF=$(awk -v s="$SIZE" 'BEGIN { split(s, a, "x"); print int((a[1] - 640 * a[2] / 480) / 2) }')
MM2_DISPLAY=gamescope MM2_GS_SIZE=$SIZE MM2_DESKTOP=off MM2_RUN_FOR=$((WAIT + 55)) MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh vkr -nomovie >/dev/null 2>&1 &
sleep 5
MM2_SCALE=$SCALE MM2_XOFF=$XOFF scripts/enter-race.sh vkr || exit 1
if [ "$WAIT" -gt 0 ]; then scripts/ctl.sh vkr down Up; sleep "$WAIT"; scripts/ctl.sh vkr up Up; fi
[ -n "${VKR_KEY:-}" ] && { scripts/ctl.sh vkr key "$VKR_KEY"; sleep 1; }   # e.g. Tab: the map
scripts/ctl.sh vkr key Escape; sleep 2
scripts/ctl.sh vkr shot "$NAME-vkr"
if [ -n "${VKR_MODERN:-}" ]; then   # also the modern mode of our renderer
  scripts/ctl.sh vkr modern; sleep 1.5; scripts/ctl.sh vkr shot "$NAME-modern"; scripts/ctl.sh vkr modern; sleep 1
fi
scripts/ctl.sh vkr vkr; sleep 1.5
scripts/ctl.sh vkr shot "$NAME-game"; scripts/ctl.sh vkr vkr; sleep 0.5
[ -n "${VKR_DUMP:-}" ] && { scripts/ctl.sh vkr vkr; sleep 1; scripts/ctl.sh vkr dump; sleep 1.5; cp work/run/vkr/game/mm2fix.frame "work/run/vkr/$NAME.frame"; }
wait   # the run ends by its own timer
# pixels that differ clearly (edges and filtering differ slightly everywhere and are ignored)
cp work/run/vkr/races-page.png "work/run/vkr/$NAME-races-page.png" 2>/dev/null
# what the renderer could not reproduce, and the last statistics line
grep -a 'NOT REPRODUCED\|not handled\|xception\|more than\|vkr:   \|lights changed' work/run/vkr/game/mm2fix.log | cut -c1-420
grep -a 'vkr: [0-9]* frames' work/run/vkr/game/mm2fix.log | tail -1 | grep -o 'skipped draws.*over the limit [0-9]*)'
magick compare -metric AE -fuzz 18% "work/run/vkr/$NAME-vkr.png" "work/run/vkr/$NAME-game.png" -compose src "work/run/vkr/$NAME-diff.png" 2>&1 | awk '{print "differing pixels:", $1}'
