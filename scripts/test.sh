#!/bin/sh
# The test suite, as a pyramid. Run inside `nix develop`.
#
#   scripts/test.sh            static: seconds, no game run. After every change.
#   scripts/test.sh smoke      + the game starts headless (Xvfb) with our DLL and reaches the
#                              menu: about 1.5 minutes. Before handing work over.
#   scripts/test.sh race       + drives in free roam on the real GPU (gamescope window on the
#                              desktop, frame-capped), one class after another: about 25 minutes. On demand, when a
#                              change touches what happens in a race.
#   scripts/test.sh soak       only the 30-minute unattended drive. On request, with a reason.
#   scripts/test.sh <level> -k <pattern>    only tests whose name matches (unittest -k)
#
# static and smoke show nothing on the desktop. race and soak open a game window, and only
# one game may run at a time: they FAIL ("NOT RUN") while another instance is running.
# A test that could not show what it is for fails; nothing at these levels is skipped.
# The tests are tests/test_<level>.py (Python unittest, run through uv).
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT/tests"
LEVEL=${1:-static}; [ $# -gt 0 ] && shift
case "$LEVEL" in
  static) MODS="test_static" ;;
  smoke)  MODS="test_static test_smoke" ;;
  race)   MODS="test_static test_smoke test_race" ;;
  soak)   MODS="test_soak" ;;
  *) echo "usage: scripts/test.sh [static|smoke|race|soak] [-k pattern]" >&2; exit 2 ;;
esac
for m in $MODS; do
  echo "== $m"
  # -f: stop a level at its first failure, so a broken build does not go on to start the game
  # exit status 5: no test of this level matches the -k pattern, which is fine
  uv run --no-project python -m unittest -f "$m" "$@" || [ $? -eq 5 ] || exit 1
done
