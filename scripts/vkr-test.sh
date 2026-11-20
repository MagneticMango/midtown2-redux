#!/bin/sh
# Short run of the experimental renderer (module vkr) at the San Francisco cruise spawn:
# screenshots with it on and off, then its log lines. Run inside `nix develop`.
#   scripts/vkr-test.sh [seconds to keep running, default 30] [extra mm2fix.ini lines for [vkr]]
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
KEEP=${1:-30}
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
trap '[ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini' EXIT
# [pad] AutoSetup=0: with a pad plugged in the game would switch to the Joystick type and ignore the driver's keys
printf '[display]\nEnabled=1\n[hud]\nEnabled=1\n[pad]\nAutoSetup=0\n[vkr]\nEnabled=1\nVerify=120\n%s\n' "${2:-}" > work/mm2fix.ini
SIZE=${MM2_GS_SIZE:-1280x800}
# menu clicks: the 640x480 menus are scaled to the window's height and centred
SCALE=$(awk -v s="$SIZE" 'BEGIN { split(s, a, "x"); print a[2] / 480 }')
XOFF=$(awk -v s="$SIZE" 'BEGIN { split(s, a, "x"); print int((a[1] - 640 * a[2] / 480) / 2) }')
MM2_DISPLAY=gamescope MM2_GS_SIZE=$SIZE MM2_DESKTOP=off MM2_RUN_FOR=$((KEEP + 65)) MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh vkr -nomovie >/dev/null 2>&1 &
sleep 5
MM2_SCALE=$SCALE MM2_XOFF=$XOFF scripts/enter-race.sh vkr || exit 1
sleep 1; scripts/ctl.sh vkr shot vkr-on; scripts/ctl.sh vkr vkr; sleep 1.2; scripts/ctl.sh vkr shot vkr-off; scripts/ctl.sh vkr vkr
if [ -n "${VKR_PAUSE:-}" ]; then    # the pause menu with the renderer on
  scripts/ctl.sh vkr key Escape; sleep 1.5; scripts/ctl.sh vkr shot vkr-pause; scripts/ctl.sh vkr key Escape; sleep 1
fi
if [ -n "${VKR_DRIVE:-}" ]; then   # drive around for KEEP seconds: exercises the texture and vertex buffer caches
  uv run --no-project scripts/soak.py vkr "$(awk -v k="$KEEP" 'BEGIN { print k / 60 }')" --roads work/assets/roads/sf.json --scale "$SCALE" 2>&1 | tee work/run/vkr/soak.log | tail -1
else sleep "$KEEP"; fi
scripts/ctl.sh vkr shot vkr-late; scripts/ctl.sh vkr vkr; sleep 1.2; scripts/ctl.sh vkr shot vkr-late-off
wait
grep -a 'vkr\|xception' work/run/vkr/game/mm2fix.log | cut -c1-330 | grep -v hooked
grep -a 'perf:' work/run/vkr/game/mm2fix.log | tail -2 | cut -c1-250
