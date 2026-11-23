#!/bin/sh
# A live session for the owner to drive: free roam without police, the experimental
# renderer on, the position overlay on (F8 effects off, F9 menu, F10 renderer, F11 mark).
# Capped at 60 fps, ends by itself. Run inside `nix develop`.
#   scripts/vkr-live.sh [minutes, default 40]
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
MIN=${1:-40}
# End a game that is still running; its gamescope then exits by itself (never kill gamescope).
pkill -x midtown2.exe
i=0; while pgrep -x midtown2.exe >/dev/null && [ $i -lt 30 ]; do sleep 1; i=$((i + 1)); done
i=0; while pgrep -x gamescope-wl >/dev/null && [ $i -lt 20 ]; do sleep 1; i=$((i + 1)); done
rm -f work/run/vkr/game/mm2fix.log
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
restore() { [ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini; }
trap restore EXIT
printf '[display]\nEnabled=1\n[hud]\nEnabled=1\n[vkr]\nEnabled=1\n[where]\nEnabled=1\n[d3dtrace]\nEnabled=1\n[pad]\nAutoSetup=0\n%s\n' "${VKR_INI:-}" > work/mm2fix.ini
MM2_DISPLAY=gamescope MM2_GS_SIZE=1280x960 MM2_DESKTOP=off MM2_RUN_FOR=$((MIN * 60)) MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh vkr -nomovie >/dev/null 2>&1 &
sleep 5
MM2_SCALE=2 MM2_XOFF=0 scripts/enter-race.sh vkr && echo "live session ready" > work/run/vkr/live.ready
restore   # the running game has its own copy
wait
