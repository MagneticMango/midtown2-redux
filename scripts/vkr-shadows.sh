#!/bin/sh
# Sun shadows of our renderer's modern mode, with and without, not paused: start a race,
# then for each number of seconds given drive on that long, stop, and take a screenshot
# with the sun's shadows and one with the game's own flat ones. Run inside `nix develop`.
#   scripts/vkr-shadows.sh <name> [seconds ...]        (default: 0, the start position)
# Output: work/run/vkr/<name>-<n>-sun.png, <name>-<n>-flat.png, <name>-<n>.png (both side by side).
# MM2_TIME, MM2_WEATHER, MM2_CITY as for enter-race.sh; VKR_INI: extra ini lines;
# VKR_TURN=Left or Right: steer that way while driving. VKR_TOGGLE=ao or
# reflections: compare with and without that effect instead (then -sun is with, -flat without).
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
NAME=${1:-shadows}; [ $# -gt 0 ] && shift
[ $# -eq 0 ] && set -- 0
TOTAL=0; for s in "$@"; do TOTAL=$((TOTAL + s + 8)); done
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
trap '[ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini' EXIT
printf '[display]\nEnabled=1\n[hud]\nEnabled=1\n[pad]\nAutoSetup=0\n[scene]\nEnabled=1\n[warp]\nEnabled=1\n[vkr]\nEnabled=1\nModern=1\n%s\n' "${VKR_INI:-}" > work/mm2fix.ini
MM2_DISPLAY=gamescope MM2_GS_SIZE=1280x960 MM2_DESKTOP=off MM2_RUN_FOR=$((TOTAL + 50)) MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh vkr -nomovie >/dev/null 2>&1 &
sleep 5
MM2_SCALE=2 MM2_XOFF=0 scripts/enter-race.sh vkr || exit 1
sleep 4   # the race's first seconds: the loading picture may still be up
if [ -n "${VKR_KEYS:-}" ]; then scripts/ctl.sh vkr key $VKR_KEYS; sleep 1; fi   # VKR_KEYS="Tab ...": keys pressed once in the race, before the pictures
if [ -n "${VKR_WARP:-}" ]; then scripts/ctl.sh vkr warp $VKR_WARP; sleep 3; fi   # VKR_WARP="x y z": start from there
n=0
for s in "$@"; do
  n=$((n + 1))
  if [ -n "${VKR_KEY_EACH:-}" ]; then scripts/ctl.sh vkr key $VKR_KEY_EACH; sleep 1; fi   # VKR_KEY_EACH=Tab: pressed before every stop (Tab steps the map: small, large, off)
  if [ "$s" -gt 0 ]; then scripts/ctl.sh vkr down Up ${VKR_TURN:-}; sleep "$s"; scripts/ctl.sh vkr up Up ${VKR_TURN:-}; scripts/ctl.sh vkr down space; sleep 3; scripts/ctl.sh vkr up space; fi
  scripts/ctl.sh vkr shot "$NAME-$n-sun"
  scripts/ctl.sh vkr "${VKR_TOGGLE:-shadows}"; sleep 1; scripts/ctl.sh vkr shot "$NAME-$n-flat"; scripts/ctl.sh vkr "${VKR_TOGGLE:-shadows}"; sleep 1
  magick "work/run/vkr/$NAME-$n-flat.png" "work/run/vkr/$NAME-$n-sun.png" +append -resize 60% "work/run/vkr/$NAME-$n.png"
done
cp work/run/vkr/game/mm2fix.status "work/run/vkr/$NAME.status"   # where the camera was at the end: fields 3 to 5
wait   # the run ends by its own timer
grep -a 'sun shadows \|NOT REPRODUCED\|xception\|failed: ' work/run/vkr/game/mm2fix.log | cut -c11-220 | sort | uniq -c | head -12
grep -a 'vkr: [0-9]* frames' work/run/vkr/game/mm2fix.log | tail -3 | grep -o 'render [0-9.]* ms per frame'
