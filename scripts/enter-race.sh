#!/bin/sh
# From a freshly started session: wait for the main menu, start a Quick Race and wait
# until the race is running. Run inside `nix develop`.
#   scripts/enter-race.sh <name>
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
NAME=${1:?name}; C="$ROOT/scripts/ctl.sh"; LOG="$ROOT/work/run/$NAME/game/mm2fix.log"
waitfor() { # <pattern> <count> <seconds>: until the log holds <count> matching lines
  i=0; until [ "$(grep -ac "$1" "$LOG" 2>/dev/null)" -ge "$2" ]; do
    i=$((i + 1)); [ "$i" -gt "$3" ] && { echo "timeout waiting for $1" >&2; return 1; }; sleep 1; done
}
waitfor 'Just before GameLoop' 1 120 || exit 1
sleep 2; "$C" "$NAME" click 525 447      # main menu: Quick Race
sleep 6; "$C" "$NAME" click 525 447      # vehicle select: Go Drive
waitfor 'Just before GameLoop' 2 180 || exit 1
sleep 3; echo "race running"
