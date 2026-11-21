#!/bin/sh
# Free roam in San Francisco at maximum traffic with the lane-following driver, then the
# lines of module traffic and any exception from the log (research finding 43). The
# experimental renderer stays off. Run inside `nix develop`.
#   scripts/traffic-test.sh <run name> [minutes, default 4] [extra mm2fix.ini lines, e.g. "[traffic]\nGuard=0"]
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
NAME=${1:?run name}; MIN=${2:-4}
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
trap '[ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini' EXIT
# [pad] AutoSetup=0: with a pad plugged in the game would switch to the Joystick type and ignore the driver's keys
printf '[display]\nEnabled=1\n[hud]\nEnabled=1\n[pad]\nAutoSetup=0\n%b\n' "${3:-}" > work/mm2fix.ini
SECS=$(awk -v m="$MIN" 'BEGIN { print int(m * 60) }')
MM2_DISPLAY=gamescope MM2_DESKTOP=off MM2_RUN_FOR=$((SECS + 90)) MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh "$NAME" -nomovie >/dev/null 2>&1 &
sleep 5
rm -f "work/run/$NAME/game/mm2fix.hitch"
MM2_SCALE=2 scripts/enter-race.sh "$NAME" || exit 1
touch "work/run/$NAME/game/mm2fix.hitch"   # module hitch, when switched on in the ini, stutters from here on
if [ -n "${TRAFFIC_STAY:-}" ]; then sleep "$SECS"   # TRAFFIC_STAY=1: stay parked where the race starts
else uv run --no-project scripts/soak.py "$NAME" "$MIN" --roads work/assets/roads/sf.json --scale 2 ${TRAFFIC_SOAK_ARGS:-} 2>&1 | tail -3; fi
scripts/ctl.sh "$NAME" shot end >/dev/null
wait
LOG=work/run/$NAME/game/mm2fix.log
grep -a 'traffic:' "$LOG" | cut -c1-330 | tail -25
echo "NULL Intersection warnings: $(grep -ac 'NULL Intersection' "$LOG"), exception records: $(grep -aci 'exception' "$LOG")"
