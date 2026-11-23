#!/bin/sh
# Which game code draws what: one frame at the cruise spawn, dumped with the code
# addresses behind every draw, then tools/drawsites.py on it. Run inside `nix develop`.
#   scripts/sites.sh [seconds to wait in the race before the dump, default 4] [drawsites.py options]
# MM2_TIME, MM2_WEATHER, MM2_CITY as for scripts/enter-race.sh.
# Output: work/run/sites/sites.txt, sites.png (the frame), game/mm2fix.frame(.sites)
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
WAIT=${1:-4}; [ $# -gt 0 ] && shift
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
trap '[ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini' EXIT
printf '[display]\nEnabled=1\n[hud]\nEnabled=1\n[pad]\nAutoSetup=0\n[d3dtrace]\nEnabled=1\n%s\n' "${SITES_INI:-}" > work/mm2fix.ini
MM2_DISPLAY=gamescope MM2_GS_SIZE=1280x960 MM2_DESKTOP=off MM2_RUN_FOR=$((WAIT + 60)) MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh sites -nomovie >/dev/null 2>&1 &
sleep 5
MM2_SCALE=2 scripts/enter-race.sh sites || exit 1
sleep "$WAIT"
scripts/ctl.sh sites shot sites >/dev/null; scripts/ctl.sh sites dump; sleep 3
cp work/run/sites/game/mm2fix.frame.sites work/run/sites/frame.sites
wait
uv run --no-project tools/drawsites.py work/run/sites/frame.sites "$@" > work/run/sites/sites.txt
wc -l work/run/sites/sites.txt
