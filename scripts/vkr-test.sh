#!/bin/sh
# Short run of the experimental renderer (module vkr) at the San Francisco cruise spawn:
# screenshots with it on and off, then its log lines. Run inside `nix develop`.
#   scripts/vkr-test.sh [seconds to keep running, default 30] [extra mm2fix.ini lines for [vkr]]
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
KEEP=${1:-30}
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
trap '[ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini' EXIT
printf '[display]\nEnabled=1\n[hud]\nEnabled=1\n[vkr]\nEnabled=1\nVerify=120\n%s\n' "${2:-}" > work/mm2fix.ini
MM2_DISPLAY=gamescope MM2_GS_SIZE=${MM2_GS_SIZE:-1280x800} MM2_DESKTOP=off MM2_RUN_FOR=$((KEEP + 55)) MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh vkr -nomovie >/dev/null 2>&1 &
sleep 5
MM2_SCALE=1.6667 MM2_XOFF=107 scripts/enter-race.sh vkr || exit 1
sleep 1; scripts/ctl.sh vkr shot vkr-on; scripts/ctl.sh vkr vkr; sleep 1.2; scripts/ctl.sh vkr shot vkr-off; scripts/ctl.sh vkr vkr
if [ -n "${VKR_DRIVE:-}" ]; then   # drive around for KEEP seconds: exercises the texture and vertex buffer caches
  uv run --no-project scripts/soak.py vkr "$(awk -v k="$KEEP" 'BEGIN { print k / 60 }')" --roads work/assets/roads/sf.json --scale 1.6667 2>&1 | tail -1
else sleep "$KEEP"; fi
scripts/ctl.sh vkr shot vkr-late; scripts/ctl.sh vkr vkr; sleep 1.2; scripts/ctl.sh vkr shot vkr-late-off
wait
grep -a 'vkr\|xception' work/run/vkr/game/mm2fix.log | cut -c1-330 | grep -v hooked
grep -a 'perf:' work/run/vkr/game/mm2fix.log | tail -2 | cut -c1-250
