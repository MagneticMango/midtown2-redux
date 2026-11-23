#!/bin/sh
# What each part of the modern look costs on the graphics card (how we work, rule 6):
# the car stands at a named place, the frame rate is capped at 60, and the load of the
# graphics card is read for ten seconds after each part is switched on, in the order a
# player would switch them on in the menu. Run inside `nix develop`, on a machine where
# nothing else uses the graphics card.
#   scripts/gpu-cost.sh [name, default cost] [x y z degrees, default: the water view]
# MM2_TIME, MM2_WEATHER as for enter-race.sh (night for the lights, rain for wet roads).
# Output: a table, also in work/run/gpucost/<name>.txt. The load is the driver's own
# figure (AMD: gpu_busy_percent); on other cards the column says "n/a" and only the
# frame rate is given.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
NAME=${1:-cost}; [ $# -gt 0 ] && shift
PLACE=${*:-66.5 0.5 85 40}
BUSY=$(ls /sys/class/drm/card*/device/gpu_busy_percent 2>/dev/null | head -1)
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
trap '[ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini' EXIT
# the shipped settings (every part off), plus the test aid that puts the car in its place
{ sed 's/^AutoSetup=1/AutoSetup=0/' packaging/mm2fix.ini; printf '\n[warp]\nEnabled=1\n'; } > work/mm2fix.ini
rm -f work/run/gpucost/game/mm2fix-graphics.ini
MM2_DISPLAY=gamescope MM2_GS_SIZE=1280x960 MM2_DESKTOP=off MM2_RUN_FOR=200 MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh gpucost -nomovie >/dev/null 2>&1 &
sleep 5
MM2_SCALE=2 MM2_XOFF=0 scripts/enter-race.sh gpucost || exit 1
sleep 4
scripts/ctl.sh gpucost warp $PLACE; sleep 4
OUT=work/run/gpucost/$NAME.txt
measure() { # label
  sleep 3
  f0=$(cut -d' ' -f2 work/run/gpucost/game/mm2fix.status); t0=$(date +%s%N)
  sum=0; n=0
  while [ $n -lt 20 ]; do
    [ -n "$BUSY" ] && sum=$((sum + $(cat "$BUSY")))
    n=$((n + 1)); sleep 0.5
  done
  f1=$(cut -d' ' -f2 work/run/gpucost/game/mm2fix.status); t1=$(date +%s%N)
  fps=$(( (f1 - f0) * 1000000000 / (t1 - t0) ))
  if [ -n "$BUSY" ]; then printf '%-44s %3d %%   %3d fps\n' "$1" $((sum / n)) "$fps"; else printf '%-44s n/a     %3d fps\n' "$1" "$fps"; fi | tee -a "$OUT"
}
printf 'GPU load at 1280x960, 60 fps cap, standing at %s (%s)\n' "$PLACE" "$(date +%F)" > "$OUT"
measure "our renderer, original look"
scripts/ctl.sh gpucost vkr;         measure "the game's own renderer"
scripts/ctl.sh gpucost vkr; sleep 1
scripts/ctl.sh gpucost modern;      measure "modern look, every part off"
scripts/ctl.sh gpucost shadows;     measure "+ sun shadows"
scripts/ctl.sh gpucost ao;          measure "+ ambient occlusion"
scripts/ctl.sh gpucost reflections; measure "+ reflections"
scripts/ctl.sh gpucost lights;      measure "+ night lights"
scripts/ctl.sh gpucost detail;      measure "+ window glass from maps"
scripts/ctl.sh gpucost ground;      measure "+ ground detail"
scripts/ctl.sh gpucost shot "$NAME-all" >/dev/null 2>&1
pkill -x midtown2.exe
wait
echo "table: $OUT"
