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
if [ "${MM2_FAST:-0}" = 1 ]; then
  # Module racesetup (a test aid, research 90) has already set time, weather and the police
  # in the game's session state: Quick Race starts that race at once (about 6 s instead of
  # 23 through the Races page). The caller switched the module on in mm2fix.ini
  # (tests/common.py, scripts/spot.sh); MM2_RACE, MM2_RACENAME and MM2_CITY need the page.
  sleep 1; "$C" "$NAME" click 525 447    # main menu: Quick Race
  sleep 3
elif [ "${MM2_COPS:-0}" = 1 ]; then
  sleep 2; "$C" "$NAME" click 525 447    # main menu: Quick Race (settings as last saved, police included)
else
  # No police (the owner's wish for every cruise test): through the Races page, where the
  # cop density slider is turned all the way down. The setting is not kept in the profile.
  sleep 2; "$C" "$NAME" click 520 330    # main menu: Races
  sleep 4
  # MM2_CITY, MM2_TIME, MM2_WEATHER: clicks on the arrows of Location, Time of Day and
  # Weather; positive = down arrow, negative = up arrow. They start at San Francisco, Noon,
  # Clear. Time: -1 morning, 1 evening, 2 night. Weather: 1 cloudy, 2 foggy, 3 raining.
  # City: 1 London. Check races-page.png for the result.
  arrows() { # <clicks> <x> <y of the up arrow> <y of the down arrow>
    n=$1; y=$4; [ "$n" -lt 0 ] && { n=$((-n)); y=$3; }
    i=0; while [ $i -lt "$n" ]; do "$C" "$NAME" click "$2" "$y"; sleep 0.5; i=$((i + 1)); done
  }
  # MM2_RACE: the kind of race, a click on its name: checkpoint or circuit (both with
  # opponents), blitz (against the clock), cruise. Default: as the profile has it.
  case "${MM2_RACE:-}" in
    cruise) "$C" "$NAME" click 117 75; sleep 1 ;;
    blitz) "$C" "$NAME" click 113 103; sleep 1 ;;
    checkpoint) "$C" "$NAME" click 145 131; sleep 1 ;;
    circuit) "$C" "$NAME" click 120 159; sleep 1 ;;
  esac
  # MM2_RACENAME: clicks on the arrows of Race Name (positive = down arrow), after MM2_RACE.
  # MM2_NAMESHOTS=1 takes a picture of the page after each click (racename-N.png).
  n=${MM2_RACENAME:-0}; y=86; [ "$n" -lt 0 ] && { n=$((-n)); y=68; }
  i=0; while [ $i -lt "$n" ]; do "$C" "$NAME" click 623 "$y"; sleep 0.7; i=$((i + 1))
    [ "${MM2_NAMESHOTS:-0}" = 1 ] && "$C" "$NAME" shot "racename-$i" >/dev/null; done
  arrows "${MM2_CITY:-0}" 624 213 229
  arrows "${MM2_TIME:-0}" 542 250 267
  arrows "${MM2_WEATHER:-0}" 542 285 301
  # cop density: left arrow, last: a change of city puts the page's sliders back to their
  # defaults, police included (the owner, 2026-11-28). Pedestrians and traffic are left as
  # the page has them.
  i=0; while [ $i -lt 20 ]; do "$C" "$NAME" click 458 399; i=$((i + 1)); done
  # MM2_TRAFFIC=0: no traffic (test runs: nothing bumps a car put somewhere; the owner's idea)
  if [ "${MM2_TRAFFIC:-}" = 0 ]; then
    i=0; while [ $i -lt 20 ]; do "$C" "$NAME" click 458 364; i=$((i + 1)); done
  fi
  sleep 0.5; "$C" "$NAME" shot races-page >/dev/null
  "$C" "$NAME" click 525 447             # Races: Select Vehicle
fi
# MM2_VEHICLE, MM2_COLOR: clicks on the arrows of Vehicle and Color on the vehicle page
# (positive = down arrow, negative = up arrow), from the profile's last car (the Panoz
# Roadster, blue). Vehicle: -7 the VW New Beetle, -14 the New Beetle RSi, -4 the Ford F-350. Check vehicle-page.png for the result.
if [ "${MM2_VEHICLE:-0}" != 0 ] || [ "${MM2_COLOR:-0}" != 0 ]; then
  sleep 5
  varrows() { n=$1; y=$4; [ "$n" -lt 0 ] && { n=$((-n)); y=$3; }
    i=0; while [ $i -lt "$n" ]; do "$C" "$NAME" click "$2" "$y"; sleep 1.5; i=$((i + 1)); done; }
  varrows "${MM2_VEHICLE:-0}" 622 278 296
  varrows "${MM2_COLOR:-0}" 622 318 334
  sleep 1; "$C" "$NAME" shot vehicle-page >/dev/null
fi
[ "${MM2_FAST:-0}" = 1 ] || sleep 6; "$C" "$NAME" click 525 447      # vehicle select: Go Drive
waitfor 'Just before GameLoop' 2 180 || exit 1
sleep 3; echo "race running"
