#!/bin/sh
# Put the car at a named benchmark place and check that the view is the one marked there:
# the camera's position (mm2fix.status) must be within 1 m of the mark and its heading
# within 4 degrees, or the script fails. Run inside `nix develop`, with nothing else
# running the game.
#   scripts/spot.sh <run name> [place, default ggb] [ini file, default: the kit's settings]
# Leaves the game running (end it with pkill -x midtown2.exe) and prints the run's folder;
# the picture <place>.png there sits beside the marked one in <place>-vs-mark.png.
# MM2_GS_SIZE as for run-wine.sh (1280x960 by default, the size of the marks); then set
# MM2_SCALE and MM2_XOFF as for ctl.sh click (2560x1440: 3 and 320).
#
# Places: car position and turn for the warp (scripts/ctl.sh <run> warp), then the camera
# the mark recorded (x y z, heading in degrees: 0 = +z, 90 = +x) and the marked picture.
#   ggb    Golden Gate bridge, south end, looking over the Palace of Fine Arts at the city;
#          the costliest view known (10,951 draws per frame); marked by the owner 2026-11-27
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
NAME=${1:?run name}; PLACE=${2:-ggb}; INI=${3:-packaging/mm2fix.ini}
case "$PLACE" in
  ggb) CAR="-1748.1 25.3 -756.5 222"; CAM="-1750.8 27.3 -759.6 42"; MARKPIC=work/report/ggb/ggb-mark.png ;;
  *) echo "spot.sh: no place called $PLACE" >&2; exit 2 ;;
esac
pgrep -x midtown2.exe >/dev/null && { echo "spot.sh: a game is already running" >&2; exit 1; }
[ -f work/mm2fix.ini ] && cp work/mm2fix.ini work/mm2fix.ini.owner
trap '[ -f work/mm2fix.ini.owner ] && mv work/mm2fix.ini.owner work/mm2fix.ini' EXIT
# The ini given, with the warp test aid; module scene must be on for the warp.
# (module racesetup, research 90: noon or MM2_TIME/MM2_WEATHER as for enter-race.sh, no police, MM2_TRAFFIC percent of
# the traffic, default as the game has it; Quick Race starts it)
{ sed 's/^AutoSetup=1/AutoSetup=0/' "$INI"; printf '\n[warp]\nEnabled=1\n[racesetup]\nEnabled=1\nTime=%d\nWeather=%d\nCops=0\nTraffic=%d\n' $((1 + ${MM2_TIME:-0})) "${MM2_WEATHER:-0}" "${MM2_TRAFFIC:--1}"; } > work/mm2fix.ini
rm -f "work/run/$NAME/game/mm2fix-graphics.ini"
MM2_DISPLAY=gamescope MM2_DESKTOP=off MM2_RUN_FOR=0 MM2_SHOTS="" MM2_EULA=0 \
  MM2_PROFILE=cruise-max scripts/run-wine.sh "$NAME" -nomovie -noaudio >/dev/null 2>&1 &
sleep 8
mv work/mm2fix.ini.owner work/mm2fix.ini 2>/dev/null   # the run has its copy
MM2_FAST=1 MM2_SCALE=${MM2_SCALE:-2} MM2_XOFF=${MM2_XOFF:-0} scripts/enter-race.sh "$NAME" || exit 1
sleep 4
scripts/ctl.sh "$NAME" warp $CAR; sleep 6
STATUS="work/run/$NAME/game/mm2fix.status"
# shellcheck disable=SC2086
if ! awk -v want="$CAM" '{ split(want, w, " ")
       h = atan2($8, $9) * 57.29578; if (h < 0) h += 360
       dh = h - w[4]; if (dh > 180) dh -= 360; if (dh < -180) dh += 360
       d = sqrt(($3 - w[1]) ^ 2 + ($4 - w[2]) ^ 2 + ($5 - w[3]) ^ 2)
       printf "camera %.1f %.1f %.1f heading %.0f: %.1f m and %.0f degrees from the mark\n", $3, $4, $5, h, d, dh
       exit !(d < 1 && dh < 4 && dh > -4) }' "$STATUS"; then
  echo "spot.sh: NOT AT THE MARK" >&2; exit 1
fi
scripts/ctl.sh "$NAME" shot "$PLACE" >/dev/null
magick "$MARKPIC" "work/run/$NAME/$PLACE.png" +append -resize 50% "work/run/$NAME/$PLACE-vs-mark.png"
echo "work/run/$NAME"
