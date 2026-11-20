#!/bin/sh
# Talk to a running scripts/run-wine.sh session (Xvfb or gamescope). Run inside `nix develop`.
#
#   scripts/ctl.sh <name> shot [file]        screenshot of the game window -> work/run/<name>/<file>.png
#   scripts/ctl.sh <name> key <keys...>      press and release keys (xdotool names)
#   scripts/ctl.sh <name> down|up <keys...>  hold / release keys
#   scripts/ctl.sh <name> click <x> <y>      left click at window coordinates
#   scripts/ctl.sh <name> log [n]            last n lines of the game's own debug output
#   scripts/ctl.sh <name> trace              one-frame Direct3D trace into mm2fix.log
#   scripts/ctl.sh <name> fixlog [n]         last n lines of mm2fix.log
#   scripts/ctl.sh <name> alive              exit 0 while the game process exists
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
NAME=${1:?name}; CMD=${2:?command}; shift 2
RUN="$ROOT/work/run/$NAME"
DISPLAY=$(cat "$RUN/display"); export DISPLAY
win() { xdotool search --onlyvisible --name 'Midtown Madness' 2>/dev/null | head -1; }
case "$CMD" in
  shot)  w=$(win); f="$RUN/${1:-shot}.png"
         if [ -n "$w" ]; then import -window "$w" "$f"; else import -window root "$f"; fi; echo "$f" ;;
  key)   for k in "$@"; do xdotool key "$k"; sleep 0.3; done ;;
  down)  for k in "$@"; do xdotool keydown "$k"; done ;;
  up)    for k in "$@"; do xdotool keyup "$k"; done ;;
  click) xdotool mousemove "$1" "$2"; sleep 0.2; xdotool mousedown 1; sleep 0.1; xdotool mouseup 1 ;;
  log)   grep -aoE 'warn:seh:dispatch_exception ".*' "$RUN/wine.log" | sed -E 's/^warn:seh:dispatch_exception //' \
           | grep -vE '^"(\\n)?"$' | awk 'NR % 2 == 1' | tail -n "${1:-30}" ;;
  trace) : > "$RUN/game/mm2fix.trace" ;;   # ask mm2fix for a one-frame Direct3D trace
  fixlog) tail -n "${1:-40}" "$RUN/game/mm2fix.log" | tr -d '\r' ;;
  alive) pgrep -f 'midtown2.exe' >/dev/null ;;
  *) echo "unknown command $CMD" >&2; exit 2 ;;
esac
