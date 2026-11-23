#!/bin/sh
# Run the game under Wine and capture what happened: the game's own debug output,
# Wine errors and timed screenshots. Run inside `nix develop`.
#
#   scripts/run-wine.sh <name> [game args...]
#
# Copies work/game to work/run/<name>/game on first use, so each named run keeps its own
# game directory and work/game stays pristine.
#
# Environment:
#   MM2_DISPLAY        xvfb (default; headless, software rendering), gamescope (a window
#                      on the real desktop with its own X server, real GPU) or desktop
#                      (straight on the desktop: no keys sent, no screenshots)
#   MM2_GS_SIZE=WxH    gamescope window and game display size (default 1280x960)
#   MM2_GS_ARGS        gamescope arguments (default "-r 60": an uncapped game starves the
#                      desktop stream encoder on the same GPU; set to "" to uncap)
#   MM2_DESKTOP=WxH    Wine virtual desktop size (default 1024x768, "off" to disable)
#   MM2_RUN_FOR=secs   kill the game after this long (default 150, 0 = never)
#   MM2_SHOTS="t t"    screenshot times in seconds (default "40 80 120")
#   MM2_KEYS="k k"     xdotool keys sent every 8 s after the EULA is accepted
#   MM2_EULA=0         do not send Alt+A (the prefix has already accepted the EULA)
#   MM2_OVERRIDES      extra WINEDLLOVERRIDES, e.g. "dinput=n,b;ddraw=n,b"
#   MM2_PROFILE        saved game settings to apply (see work/profiles)
#   MM2_FIX            launch | proxy | off: how our mm2fix.dll gets into the game
#   MM2_WINEDEBUG      WINEDEBUG channels (default fixme-all,err+all,+seh)
#   MM2_VALIDATE=file  run the game under the Vulkan validation layer, messages to that file
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
NAME=${1:?usage: run-wine.sh <name> [game args...]}; shift
RUN="$ROOT/work/run/$NAME"
GAME="$RUN/game"

# Re-exec inside an isolated display, so synthetic input and screenshots touch only the game.
if [ -z "${MM2_IN_XVFB:-}" ]; then
  case "${MM2_DISPLAY:-xvfb}" in
    xvfb) MM2_IN_XVFB=1 exec xvfb-run -a -s "-screen 0 1920x1080x24" "$0" "$NAME" "$@" ;;
    gamescope)
      size=${MM2_GS_SIZE:-1280x960}
      MM2_IN_XVFB=1 exec gamescope -W "${size%x*}" -H "${size#*x}" -w "${size%x*}" -h "${size#*x}" \
        ${MM2_GS_ARGS--r 60} -- "$0" "$NAME" "$@" ;;
    desktop) ;;
    *) echo "run-wine.sh: MM2_DISPLAY=$MM2_DISPLAY is not a display this script knows (xvfb, gamescope, desktop)" >&2; exit 2 ;;
  esac
fi

[ -d "$ROOT/work/game" ] || "$ROOT/scripts/unpack.sh"
mkdir -p "$RUN"
[ -d "$GAME" ] || cp -r "$ROOT/work/game" "$GAME"
rm -f "$GAME/MM2.lock"   # left behind by a killed run; removed so runs stay comparable

export WINEPREFIX="${MM2_PREFIX:-$ROOT/work/prefix}"   # MM2_PREFIX: a second prefix lets two runs coexist
# winedbg disabled: a crash ends the process, with the fault in the +seh log, instead of
# waiting on a dialog.
export WINEDLLOVERRIDES="winemenubuilder.exe=d;mscoree=d;mshtml=d;winedbg.exe=d${MM2_OVERRIDES:+;$MM2_OVERRIDES}"
if [ ! -f "$WINEPREFIX/system.reg" ]; then
  WINEDEBUG=-all wineboot -i
  wineserver -w
fi

DESKTOP=${MM2_DESKTOP:-1024x768}
if [ "$DESKTOP" = off ]; then
  WINEDEBUG=-all wine reg delete 'HKCU\Software\Wine\Explorer' /v Desktop /f >/dev/null 2>&1 || true
else
  WINEDEBUG=-all wine reg add 'HKCU\Software\Wine\Explorer' /v Desktop /d Default /f >/dev/null
  WINEDEBUG=-all wine reg add 'HKCU\Software\Wine\Explorer\Desktops' /v Default /d "$DESKTOP" /f >/dev/null
fi
wineserver -w

# Our own binaries: MM2_FIX=launch (default when build/ exists) starts the game through
# mm2launch.exe; proxy installs the dinput.dll stand-in; off runs the untouched game.
FIX=${MM2_FIX:-$([ -f "$ROOT/build/mm2fix.dll" ] && echo launch || echo off)}
rm -f "$GAME/mm2fix.dll" "$GAME/mm2launch.exe" "$GAME/dinput.dll" "$GAME/mm2fix.trace"
EXE=midtown2.exe
case "$FIX" in
  launch) cp "$ROOT/build/mm2fix.dll" "$ROOT/build/mm2launch.exe" "$GAME/"; EXE=mm2launch.exe ;;
  proxy)  cp "$ROOT/build/mm2fix.dll" "$ROOT/build/dinput.dll" "$GAME/" ;;
esac
# MM2_PROFILE=<name>: copy saved player settings (work/profiles/<name>: players/, gfxconf.dat)
# over the run's game folder, e.g. "max" for maximum detail and draw distance.
if [ -n "${MM2_PROFILE:-}" ]; then cp -r "$ROOT/work/profiles/$MM2_PROFILE/." "$GAME/"; fi
[ -f "$ROOT/work/mm2fix.ini" ] && cp "$ROOT/work/mm2fix.ini" "$GAME/" || rm -f "$GAME/mm2fix.ini"
# What the menu (F9) saved in an earlier run of this name would win over mm2fix.ini: a
# test starts without it. MM2_KEEP_GRAPHICS=1 keeps it (the owner's play sessions).
[ "${MM2_KEEP_GRAPHICS:-0}" = 1 ] || rm -f "$GAME/mm2fix-graphics.ini"
# MM2_GRAPHICS_INI=<file>: that file as what the menu saved (the test of saved settings)
[ -n "${MM2_GRAPHICS_INI:-}" ] && cp "$MM2_GRAPHICS_INI" "$GAME/mm2fix-graphics.ini"
# the kit's hand-made glass masks (packaging/mm2fix-masks.bin): only with MM2_MASKS=1, as a player has them
rm -f "$GAME/mm2fix-masks.bin"
if [ "${MM2_MASKS:-0}" = 1 ] && [ -f "$ROOT/packaging/mm2fix-masks.bin" ]; then cp "$ROOT/packaging/mm2fix-masks.bin" "$GAME/"; fi
# surface-detail maps made by tools/detailmaps.py (MM2_MAPS=off: none)
rm -rf "$GAME/mm2fix-maps"
if [ "${MM2_MAPS:-on}" != off ] && [ -d "$ROOT/work/maps" ]; then mkdir -p "$GAME/mm2fix-maps" && cp "$ROOT"/work/maps/*.pam "$GAME/mm2fix-maps/"; cp "$ROOT"/work/maps/*.none "$GAME/mm2fix-maps/" 2>/dev/null || true; fi

LOG="$RUN/wine.log"
echo "${DISPLAY:-}" > "$RUN/display"   # lets scripts/ctl.sh talk to this run
# MM2_VALIDATE=<file>: the game (not gamescope around it) runs under the Vulkan validation
# layer, which writes to that file. The layer comes from the flake (MM2_VK_LAYERS).
if [ -n "${MM2_VALIDATE:-}" ]; then
  [ -n "${MM2_VK_LAYERS:-}" ] || { echo "run-wine.sh: MM2_VALIDATE needs MM2_VK_LAYERS (run inside nix develop)" >&2; exit 2; }
  export VK_LAYER_PATH="$MM2_VK_LAYERS" VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_KHRONOS_VALIDATION_LOG_FILENAME="$MM2_VALIDATE"
fi
# MM2_NO_VULKAN=1: the game (not gamescope around it) finds no Vulkan driver: the test that
# the game's own picture stays on a machine without Vulkan.
[ "${MM2_NO_VULKAN:-0}" = 1 ] && export VK_DRIVER_FILES=/nonexistent VK_ICD_FILENAMES=/nonexistent VK_ADD_DRIVER_FILES=
export WINEDEBUG="${MM2_WINEDEBUG:-fixme-all,err+all,+seh}"
cd "$GAME"
wine --version > "$LOG"

# Synthetic keys and root-window screenshots only in Xvfb: on a real desktop they would
# hit whatever window has focus and capture the whole screen.
if [ -n "${MM2_IN_XVFB:-}" ]; then
  # The EULA dialog shows on first start of a fresh prefix: Alt+A accepts it.
  [ "${MM2_EULA:-1}" = 1 ] && ( sleep 25; xdotool key alt+a ) &
  ( sleep 33; for k in ${MM2_KEYS:-}; do xdotool key "$k"; sleep 8; done ) &
  ( prev=0; for t in ${MM2_SHOTS-40 80 120}; do sleep $((t - prev)); prev=$t
      "$ROOT/scripts/ctl.sh" "$NAME" shot "shot-$t" || true; done ) &
fi

RUN_FOR=${MM2_RUN_FOR:-150}
set +e
if [ "$RUN_FOR" = 0 ]; then wine "$EXE" "$@" >> "$LOG" 2>&1
else timeout "$RUN_FOR" wine "$EXE" "$@" >> "$LOG" 2>&1; fi
echo "exit=$?" >> "$LOG"
set -e
wineserver -k 2>/dev/null || true

# The game prints through OutputDebugString; Wine logs each line twice under +seh.
grep -oE 'warn:seh:dispatch_exception ".*' "$LOG" | sed -E 's/^warn:seh:dispatch_exception //' \
  | grep -vE '^"(\\n)?"$' | awk 'NR % 2 == 1' > "$RUN/game.log" || true
echo "run '$NAME': $(tail -1 "$LOG"); game output in $RUN/game.log, screenshots in $RUN/"
