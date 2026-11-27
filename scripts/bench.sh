#!/bin/sh
# The benchmark at a named place (scripts/spot.sh): the car stands at the mark, the game
# runs capped at 60 fps for 45 s, and the last three of each timing line of the log are
# kept (perf, renderer time and counts, the capture's statistics, the graphics card's load
# over 30 s), with a picture of the
# paused frame (Escape: the game's pause menu over a still scene). Run inside `nix develop`
# with nothing else on the graphics card.
#   scripts/bench.sh <name> [place, default ggb] [ini, default the kit's]
# MM2_GS_SIZE, MM2_SCALE, MM2_XOFF as for spot.sh. Output: work/report/bench/<name>.txt and
# <name>-paused.png; the run is work/run/bench-<name>.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
NAME=${1:?name}; PLACE=${2:-ggb}; INI=${3:-packaging/mm2fix.ini}
RUN=bench-$NAME; OUT=work/report/bench; mkdir -p "$OUT"
scripts/spot.sh "$RUN" "$PLACE" "$INI" >/dev/null || { pkill -x midtown2.exe; exit 1; }
sleep 15
# the graphics card's load (AMD: the driver's own figure), 30 s in steps of half a second
BUSY=$(ls /sys/class/drm/card*/device/gpu_busy_percent 2>/dev/null | head -1)
sum=0; n=0; while [ $n -lt 60 ]; do [ -n "$BUSY" ] && sum=$((sum + $(cat "$BUSY"))); n=$((n + 1)); sleep 0.5; done
LOG=work/run/$RUN/game/mm2fix.log
{
  echo "bench $NAME at $PLACE, $(date '+%F %T'), size ${MM2_GS_SIZE:-1280x960}, ini $INI, commit $(git rev-parse --short HEAD)$(git diff --quiet || echo ' (with changes)')"
  grep -a 'what this device offers' "$LOG" | head -2
  [ -n "$BUSY" ] && echo "gpu load: $((sum / n)) % (mean of 30 s)" || echo "gpu load: n/a"
  for pat in 'perf: ' 'vkr: renderer time per frame' 'vkr: renderer counts per frame' 'draws per frame, capture'; do grep -a "$pat" "$LOG" | tail -3; done
} | sed 's/^[0-9]* //' > "$OUT/$NAME.txt"
scripts/ctl.sh "$RUN" key Escape; sleep 2
scripts/ctl.sh "$RUN" shot paused >/dev/null && cp "work/run/$RUN/paused.png" "$OUT/$NAME-paused.png"
pkill -x midtown2.exe
cat "$OUT/$NAME.txt"
