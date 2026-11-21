#!/bin/sh
# The experimental renderer across a change of phase: race, back to the menus, race again.
# Screenshots of each stage and the renderer's log lines. Run inside `nix develop`.
#   scripts/vkr-menu.sh
# Output: work/run/vkr/menu-1-race.png, menu-2-menu.png, menu-3-race.png
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
trap '[ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini' EXIT
printf '[display]\nEnabled=1\n[hud]\nEnabled=1\n[pad]\nAutoSetup=0\n[vkr]\nEnabled=1\nVerify=120\n%s\n' "${VKR_INI:-}" > work/mm2fix.ini
C=scripts/ctl.sh; LOG=work/run/vkr/game/mm2fix.log
MM2_DISPLAY=gamescope MM2_GS_SIZE=1280x960 MM2_DESKTOP=off MM2_RUN_FOR=150 MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh vkr -nomovie >/dev/null 2>&1 &
sleep 5
MM2_SCALE=2 scripts/enter-race.sh vkr || exit 1
sleep 3; $C vkr shot menu-1-race
$C vkr key Escape; sleep 2
$C vkr click 640 422                      # pause menu (window coordinates): Quit to Race Menu
i=0; until [ "$(grep -ac 'Just before GameLoop' "$LOG")" -ge 3 ] || [ $i -gt 60 ]; do sleep 1; i=$((i + 1)); done
sleep 4; $C vkr shot menu-2-menu
MM2_SCALE=2 $C vkr click 525 447          # Select Vehicle
sleep 6; MM2_SCALE=2 $C vkr click 525 447 # Go Drive
i=0; until [ "$(grep -ac 'Just before GameLoop' "$LOG")" -ge 4 ] || [ $i -gt 120 ]; do sleep 1; i=$((i + 1)); done
sleep 5; $C vkr shot menu-3-race
sleep 12
wait
grep -a 'Just before GameLoop\|vkr: \(hooked\|swapchain\|output\|Vulkan\|renderer\)\|NOT REPRODUCED\|not handled\|xception' "$LOG" | cut -c1-200
grep -a 'vkr: [0-9]* frames' "$LOG" | tail -1 | grep -o 'vkr: [0-9]* frames, [0-9]* draws per frame\|skipped draws.*over the limit [0-9]*)'
