#!/bin/sh
# Drive unattended in an already running race (see run-wine.sh, ctl.sh) until the game
# dies, hangs or the time is up. Run inside `nix develop`.
#
#   scripts/soak.sh <name> [minutes]
#
# Holds accelerate, steers at random, reverses now and then to get unstuck. Every minute it
# takes a screenshot and appends a status line to work/run/<name>/soak.log. A screen that
# stays identical for three minutes counts as a hang.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
NAME=${1:?name}; MINUTES=${2:-30}
RUN="$ROOT/work/run/$NAME"; C="$ROOT/scripts/ctl.sh"
DISPLAY=$(cat "$RUN/display"); export DISPLAY
gamepid() { ps -eo pid,comm | awk '$2 ~ /^midtown2/ {print $1; exit}'; }
log() { echo "$(date +%H:%M:%S) $*" | tee -a "$RUN/soak.log"; }

start=$(date +%s); last_sum=; same=0; n=0
log "soak start, ${MINUTES} min"
xdotool keydown Up
while :; do
  now=$(date +%s); el=$((now - start))
  pid=$(gamepid)
  if [ -z "$pid" ]; then log "RESULT died after ${el}s"; break; fi
  if [ "$el" -ge $((MINUTES * 60)) ]; then log "RESULT survived ${el}s"; break; fi
  # steer: mostly straight, sometimes a turn, sometimes back up
  r=$(( $(od -An -N1 -tu1 /dev/urandom) % 10 ))
  case $r in
    0|1|2) xdotool keydown Left;  sleep 0.6; xdotool keyup Left ;;
    3|4|5) xdotool keydown Right; sleep 0.6; xdotool keyup Right ;;
    6)     xdotool keyup Up; xdotool keydown Down; sleep 2.5; xdotool keyup Down; xdotool keydown Up ;;
    *)     sleep 1.5 ;;
  esac
  sleep 1
  if [ $((now / 60)) -ne $((${prev_min:-0})) ]; then
    prev_min=$((now / 60)); n=$((n + 1))
    "$C" "$NAME" shot "soak-$(printf %03d $n)" >/dev/null 2>&1
    sum=$(sha1sum < "$RUN/soak-$(printf %03d $n).png")
    if [ "$sum" = "$last_sum" ]; then same=$((same + 1)); else same=0; fi; last_sum=$sum
    heap=$("$C" "$NAME" log 400 2>/dev/null | grep -a 'Heap MemUsed' | tail -1)
    log "t=${el}s pid=$pid rss=$(ps -o rss= -p "$pid" | tr -d ' ')kB cpu=$(ps -o pcpu= -p "$pid" | tr -d ' ') same=$same $heap"
    if [ "$same" -ge 3 ]; then log "RESULT hang (screen unchanged 3 min) after ${el}s"; break; fi
  fi
done
xdotool keyup Up 2>/dev/null
