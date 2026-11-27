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
  shot)  f="$RUN/${1:-shot}.png"
         # Under gamescope ask the compositor for the picture (SIGUSR2 writes an AVIF to
         # /tmp): reading the X window there returns stale content, up to seconds old.
         gs=$(pgrep -x gamescope-wl | while read -r pid; do
                tr '\0' ' ' < "/proc/$pid/cmdline" | grep -q "run-wine.sh $NAME " && echo "$pid"; done | head -1)
         if [ -n "$gs" ]; then
           before=$(ls /tmp/gamescope_*.avif 2>/dev/null | wc -l)
           kill -USR2 "$gs"; i=0
           until [ "$(ls /tmp/gamescope_*.avif 2>/dev/null | wc -l)" -gt "$before" ] || [ $i -ge 50 ]; do sleep 0.1; i=$((i + 1)); done
           sleep 0.3; new=$(ls -t /tmp/gamescope_*.avif 2>/dev/null | head -1)
           [ -n "$new" ] && magick "$new" "$f" && rm -f "$new"
         else
           w=$(win)
           if [ -n "$w" ]; then import -window "$w" "$f"; else import -window root "$f"; fi
         fi
         echo "$f" ;;
  key)   for k in "$@"; do xdotool key "$k"; sleep 0.3; done ;;
  down)  for k in "$@"; do xdotool keydown "$k"; done ;;
  up)    for k in "$@"; do xdotool keyup "$k"; done ;;
  click) # MM2_SCALE / MM2_XOFF: with the display module the 640x480 menus are scaled and
         # centred; pass menu coordinates, e.g. MM2_SCALE=2.25 MM2_XOFF=240 at 1920x1080.
         xdotool mousemove $(awk -v x="$1" -v y="$2" -v s="${MM2_SCALE:-1}" -v o="${MM2_XOFF:-0}" 'BEGIN { printf "%d %d", x * s + o, y * s }'); sleep 0.2; xdotool mousedown 1; sleep 0.1; xdotool mouseup 1 ;;
  log)   grep -aoE 'warn:seh:dispatch_exception ".*' "$RUN/wine.log" | sed -E 's/^warn:seh:dispatch_exception //' \
           | grep -vE '^"(\\n)?"$' | awk 'NR % 2 == 1' | tail -n "${1:-30}" ;;
  trace) : > "$RUN/game/mm2fix.trace" ;;   # ask mm2fix for a one-frame Direct3D trace
  dump) rm -f "$RUN/game/mm2fix.frame"; : > "$RUN/game/mm2fix.dump" ;;   # one frame's draw stream -> game/mm2fix.frame
  vkr) : > "$RUN/game/mm2fix.vkr" ;;   # toggle the experimental renderer (module vkr)
  layerwalls) : > "$RUN/game/mm2fix.layerwalls" ;;   # module vkr: walls drawn twice in one plane layered or not (research 64)
  kinds) : > "$RUN/game/mm2fix.kinds" ;;   # module vkr: tint the picture by what each draw belongs to
  modern) : > "$RUN/game/mm2fix.modern" ;;   # module vkr: switch between the original look and the modern mode
  warp) printf '%s %s %s %s\n' "$1" "$2" "$3" "${4:-0}" > "$RUN/game/mm2fix.warp" ;;   # module warp (test aid): put the player's car at x y z
  ground) : > "$RUN/game/mm2fix.ground" ;;   # module vkr, modern mode: the grain on roads, pavements and grass on or off
  relief) : > "$RUN/game/mm2fix.relief" ;;   # module vkr, modern mode: the windows' depth in the wall on or off
  detail) : > "$RUN/game/mm2fix.detail" ;;   # module vkr, modern mode: surface detail (the textures' maps) on or off
  lights) : > "$RUN/game/mm2fix.lights" ;;   # module vkr, modern mode: night lights on or off
  reflections) : > "$RUN/game/mm2fix.reflections" ;;   # module vkr, modern mode: reflections on or off
  beam) : > "$RUN/game/mm2fix.beam" ;;   # module vkr, modern mode: headlight beams with soft or hard sides (research 80)
  lightfade) : > "$RUN/game/mm2fix.lightfade" ;; # module vkr, modern mode: lights of cars fading in and out, or popping as before (research 91)
  traffic) : > "$RUN/game/mm2fix.traffic" ;;   # module vkr, modern mode: lights of traffic not drawn on or off (research 78)
  ao) : > "$RUN/game/mm2fix.ao" ;;             # module vkr, modern mode: ambient occlusion on or off
  shadows) : > "$RUN/game/mm2fix.shadows" ;;   # module vkr, modern mode: sun shadows on or off
  taa) : > "$RUN/game/mm2fix.taa" ;;           # module vkr, enhanced option: temporal smoothing on or off (research 86)
  bloom) : > "$RUN/game/mm2fix.bloom" ;;        # module vkr, enhanced option: bloom on or off (research 87)
  sky) : > "$RUN/game/mm2fix.sky" ;;            # module vkr, enhanced option: the physically based sky on or off (research 88)
  fog) : > "$RUN/game/mm2fix.fog" ;;            # module vkr, enhanced option: the distance fog reshaped on or off (research 95)
  volumetric) : > "$RUN/game/mm2fix.volumetric" ;;  # module vkr, enhanced option: volumetric light on or off (research 96)
  flare) : > "$RUN/game/mm2fix.flare" ;;          # module vkr, enhanced option: the lens flare on or off (research 97)
  freeze) : > "$RUN/game/mm2fix.freeze" ;;        # module freeze: the game frozen or going on, no menu (research 98)
  materials) : > "$RUN/game/mm2fix.materials" ;;  # module vkr, enhanced option: the physical materials on or off (research 89)
  exposure) : > "$RUN/game/mm2fix.exposure" ;;  # module vkr, enhanced option: automatic exposure on or off (research 87)
  motionblur) : > "$RUN/game/mm2fix.motionblur" ;;  # module vkr, enhanced option: motion blur on or off (research 87)
  batch) : > "$RUN/game/mm2fix.batch" ;;       # module vkr: the city's draws joined or one by one (research 83; the picture must not change)
  mark) : > "$RUN/game/mm2fix.mark" ;;   # module where: log the position and dump the frame to game/mm2fix.markN.frame
  fixlog) tail -n "${1:-40}" "$RUN/game/mm2fix.log" | tr -d '\r' ;;
  alive) pgrep -x midtown2.exe >/dev/null ;;
  *) echo "unknown command $CMD" >&2; exit 2 ;;
esac
