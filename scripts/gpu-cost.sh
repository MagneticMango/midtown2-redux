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
# frame rate is given. Each row is three readings of ten seconds: their mean and their
# lowest and highest. A row whose part did not show itself at work in the game's log
# while it was measured says VOID instead of a figure (research 63: the first table's
# last two rows were taken while window glass and ground detail never came on).
# The script refuses to start while the card is busy (MM2_COST_ANYWAY=1 overrides).
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
NAME=${1:-cost}; [ $# -gt 0 ] && shift
PLACE=${*:-66.5 0.5 85 220}   # (the water view, facing the bay; 40 until research 107 faced the quay)
BUSY=$(ls /sys/class/drm/card*/device/gpu_busy_percent 2>/dev/null | head -1)
if [ -n "$BUSY" ] && [ "${MM2_COST_ANYWAY:-0}" != 1 ]; then
  sum=0; n=0; while [ $n -lt 10 ]; do sum=$((sum + $(cat "$BUSY"))); n=$((n + 1)); sleep 0.5; done
  [ $((sum / n)) -gt 4 ] && { echo "the graphics card is at $((sum / n)) % before the game starts: figures would mean nothing (MM2_COST_ANYWAY=1 to go on)"; exit 1; }
fi
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
trap '[ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini' EXIT
# the kit's original-look settings (every part off), plus the test aid that puts the car in its place
{ scripts/original-ini.sh packaging/mm2fix.ini | sed 's/^AutoSetup=1/AutoSetup=0/'; printf '\n[warp]\nEnabled=1\n'; } > work/mm2fix.ini
rm -f work/run/gpucost/game/mm2fix-graphics.ini
MM2_DISPLAY=gamescope MM2_GS_SIZE=1280x960 MM2_DESKTOP=off MM2_RUN_FOR=520 MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh gpucost -nomovie >/dev/null 2>&1 &
sleep 5
MM2_SCALE=2 MM2_XOFF=0 scripts/enter-race.sh gpucost || exit 1
sleep 4
scripts/ctl.sh gpucost warp $PLACE; sleep 4
OUT=work/run/gpucost/$NAME.txt
LOG=work/run/gpucost/game/mm2fix.log
MARK=0
switch() { MARK=$(wc -c < "$LOG"); scripts/ctl.sh gpucost "$1"; }   # remembers where the log stood before the switch
reading() { # ten seconds: prints "load fps"
  f0=$(cut -d' ' -f2 work/run/gpucost/game/mm2fix.status); t0=$(date +%s%N)
  sum=0; n=0
  while [ $n -lt 20 ]; do
    [ -n "$BUSY" ] && sum=$((sum + $(cat "$BUSY")))
    n=$((n + 1)); sleep 0.5
  done
  f1=$(cut -d' ' -f2 work/run/gpucost/game/mm2fix.status); t1=$(date +%s%N)
  echo "$((sum / n)) $(( (f1 - f0) * 1000000000 / (t1 - t0) ))"
}
measure() { # label [pattern the log must show since the last switch, or the row is void] [pattern the log must show anywhere]
  sleep 3
  LABEL_=$1; PAT_=${2:-}
  set -- "$1" "${2:-}" "${3:-}" $(reading) $(reading) $(reading)
  also=$3; shift 3; set -- "$LABEL_" "$PAT_" "$@"
  lo=$3; hi=$3; for v in $5 $7; do [ "$v" -lt "$lo" ] && lo=$v; [ "$v" -gt "$hi" ] && hi=$v; done
  fps=$(( ($4 + $6 + $8) / 3 ))
  if [ -n "$2" ] && ! tail -c +$((MARK + 1)) "$LOG" | grep -aEq "$2"; then
    printf '%-44s VOID: the log does not show the part at work (%s)\n' "$1" "$2"
  elif [ -n "$also" ] && ! grep -aEq "$also" "$LOG"; then
    printf '%-44s VOID: the log does not show the part at work (%s)\n' "$1" "$also"
  elif [ -n "$BUSY" ]; then printf '%-44s %3d %%  (%d to %d)   %3d fps\n' "$1" $(( ($3 + $5 + $7) / 3 )) "$lo" "$hi" "$fps"
  else printf '%-44s n/a     %3d fps\n' "$1" "$fps"; fi | tee -a "$OUT"
}
printf 'GPU load at 1280x960, 60 fps cap, standing at %s (%s); three readings of 10 s per row: mean (lowest to highest)\n' "$PLACE" "$(date +%F)" > "$OUT"
measure "our renderer, original look"
switch vkr;         measure "the game's own renderer"
switch vkr; sleep 1
switch modern;      measure "modern look, every part off" "vkr: modern mode"
switch shadows;     measure "+ sun shadows" "sun shadows drawn,"
switch ao;          measure "+ ambient occlusion" "ambient occlusion drawn"
switch reflections; measure "+ reflections" "reflections drawn"
switch lights;      measure "+ night lights" "vkr: night lights on"
switch detail;      measure "+ window glass from maps" "surface detail on: ([3-9][0-9]|[0-9]{3,}) textures drawn with a map"
switch ground;      measure "+ ground detail" "vkr: ground detail .* on \\(" "ground map for [A-Za-z0-9_]+ \([0-9]+x[0-9]+\): joints"
scripts/ctl.sh gpucost shot "$NAME-all" >/dev/null 2>&1
pkill -x midtown2.exe
wait
echo "table: $OUT"
