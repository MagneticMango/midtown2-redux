#!/bin/sh
# Where a frame's processor time goes, standing at the start of a race (research 73, 74,
# 76): the game starts with the kit's settings (plus an optional sed expression on them),
# enters the race, stands, and the statistics lines of mm2fix.log are printed: frames per
# second and the game's drawing phase (perf:), our capture, 2D layer and renderer (vkr:),
# and the renderer's parts. Run inside `nix develop`, on a machine where nothing else is
# busy, one game at a time.
#   scripts/cpu-cost.sh <name> <race kind: cruise|blitz|checkpoint|circuit> ['sed expression']
# Environment: GS (window size, default 1280x960) with SCALE and XOFF as for ctl.sh clicks
# (2560x1440: GS=2560x1440 SCALE=3 XOFF=320), RACENAME (enter-race.sh MM2_RACENAME;
# Blitz 2 = Amazing Grace), SAMPLES (half seconds of graphics card load to read, default
# 40), PROFILE=1 (12 s of `perf record` on the game, to work/report/review/prof-<name>.data;
# then scripts/cpu-funcs.sh <name>). The frame limit stays unless the sed expression lifts
# it ('s/^MaxFps=-1/MaxFps=0/': an uncapped run, to be said first).
# Output also kept: work/report/review/perf-<name>.log.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
NAME=$1; KIND=$2; EDIT=${3:-}
BUSY=$(ls /sys/class/drm/card*/device/gpu_busy_percent 2>/dev/null | head -1)
if pgrep -x midtown2.exe >/dev/null; then echo "another game is running: not measured" >&2; exit 1; fi
cp work/mm2fix.ini work/mm2fix.ini.cpucost
trap 'mv work/mm2fix.ini.cpucost work/mm2fix.ini' EXIT
sed 's/^AutoSetup=1/AutoSetup=0/' packaging/mm2fix.ini | sed "${EDIT:-s/^$//}" > work/mm2fix.ini
rm -f "work/run/$NAME/game/mm2fix.log"
MM2_DISPLAY=gamescope MM2_GS_SIZE=${GS:-1280x960} MM2_DESKTOP=off MM2_RUN_FOR=150 MM2_SHOTS="" MM2_EULA=0 MM2_PROFILE=max \
  scripts/run-wine.sh "$NAME" -nomovie >/dev/null 2>&1 &
timeout 5 tail -f /dev/null
MM2_SCALE=${SCALE:-2} MM2_XOFF=${XOFF:-0} MM2_RACE=$KIND MM2_RACENAME=${RACENAME:-0} scripts/enter-race.sh "$NAME" 2>&1 | tail -1
timeout 6 tail -f /dev/null; scripts/ctl.sh "$NAME" shot start >/dev/null 2>&1
if [ -n "${PROFILE:-}" ]; then
  perf record -F 1999 -p "$(pgrep -x midtown2.exe | head -1)" -o "work/report/review/prof-$NAME.data" -- timeout 12 tail -f /dev/null >/dev/null 2>&1
fi
sum=0; n=0
if [ -n "$BUSY" ]; then
  while [ $n -lt "${SAMPLES:-40}" ]; do sum=$((sum + $(cat "$BUSY"))); n=$((n + 1)); timeout 0.5 tail -f /dev/null; done
  echo "$NAME: graphics card load $((sum / n)) %"
else
  timeout $(( ${SAMPLES:-40} / 2 )) tail -f /dev/null
fi
cp "work/run/$NAME/game/mm2fix.log" "work/report/review/perf-$NAME.log"
pkill -x midtown2.exe; wait
L=work/report/review/perf-$NAME.log
grep -a "perf:" "$L" | cut -c11-330 | tail -"${TAIL:-2}"
grep -a "vkr: [0-9]* frames" "$L" | cut -c11-130 | tail -"${TAIL:-2}"
grep -a "renderer time per frame" "$L" | cut -c11- | tail -1
grep -a "renderer counts per frame" "$L" | cut -c11- | tail -1
