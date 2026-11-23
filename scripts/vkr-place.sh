#!/bin/sh
# Drive forward from the spawn for a while, stop, and record the place through both
# renderers without pausing: screenshots and a frame dump (module where's mark).
#   scripts/vkr-place.sh [seconds to drive, default 12] [name, default place]
# Output in work/run/vkr: <name>-vkr.png, <name>-game.png, <name>.frame
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
DRIVE=${1:-12}; NAME=${2:-place}
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
trap '[ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini' EXIT
printf '[display]\nEnabled=1\n[hud]\nEnabled=1\n[pad]\nAutoSetup=0\n[vkr]\nEnabled=1\n[where]\nEnabled=1\n[d3dtrace]\nEnabled=1\n%s\n' "${VKR_INI:-}" > work/mm2fix.ini
MM2_DISPLAY=gamescope MM2_GS_SIZE=1280x960 MM2_DESKTOP=off MM2_RUN_FOR=$((DRIVE + 50)) MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh vkr -nomovie >/dev/null 2>&1 &
sleep 5
MM2_SCALE=2 MM2_XOFF=0 scripts/enter-race.sh vkr || exit 1
if [ "$DRIVE" -gt 0 ]; then
  scripts/ctl.sh vkr down Up; sleep "$DRIVE"; scripts/ctl.sh vkr up Up
  scripts/ctl.sh vkr down space; sleep 4; scripts/ctl.sh vkr up space
fi
# at the spawn (0 seconds) everything must happen before the bus arrives, about 8 s in
scripts/ctl.sh vkr shot "$NAME-vkr" >/dev/null
scripts/ctl.sh vkr vkr; sleep 1
scripts/ctl.sh vkr mark; sleep 1.5
scripts/ctl.sh vkr shot "$NAME-game" >/dev/null; sleep 1.5
cp work/run/vkr/game/mm2fix.mark1.frame "work/run/vkr/$NAME.frame"
grep -a 'where: mark' work/run/vkr/game/mm2fix.log | tail -1 | cut -c10-
wait
