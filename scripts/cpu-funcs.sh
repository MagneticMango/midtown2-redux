#!/bin/sh
# The share of a profile's samples in each function of our DLL (research 76), from a
# run of scripts/cpu-cost.sh with PROFILE=1. Wine loads mm2fix.dll into memory without a
# file behind it (its sections are not page-aligned), so perf names those samples
# "[JIT]"; the address the DLL was loaded at is read from the run's log ("our DLL is at")
# and the addresses are looked up in build/mm2fix.dll, which must be the build that ran.
# Shares are of all the game process's samples (every thread). Run inside `nix develop`.
#   scripts/cpu-funcs.sh <name> [how many lines, default 20] [lines: per source line]
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
NAME=$1; N=${2:-20}; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
BASE=$(grep -a -o "our DLL is at [0-9A-Fa-fx]*" "work/report/review/perf-$NAME.log" | tail -1 | awk '{print $NF}')
[ -n "$BASE" ] || { echo "no load address in work/report/review/perf-$NAME.log" >&2; exit 1; }
PREF=$(i686-w64-mingw32-objdump -p build/mm2fix.dll | awk '/ImageBase/ {print $2}')
perf report -i "work/report/review/prof-$NAME.data" --sort dso,sym --stdio 2>/dev/null | grep "\[JIT\]" | awk '{print $1, $NF}' | tr -d '%' > "$T/jit"
awk -v b="0x$BASE" -v p="0x$PREF" '{printf "0x%x\n", strtonum($2) - strtonum(b) + strtonum(p)}' "$T/jit" > "$T/addr"
if [ "${3:-}" = lines ]; then
  i686-w64-mingw32-addr2line -f -e build/mm2fix.dll @"$T/addr" | paste - - | awk '{n = split($2, a, "/"); print $1 "@" a[n]}' > "$T/fn"
else
  i686-w64-mingw32-addr2line -f -e build/mm2fix.dll @"$T/addr" | paste - - | awk '{print $1}' > "$T/fn"
fi
paste "$T/jit" "$T/fn" | awk '{s[$3] += $1} END {for (f in s) printf "%6.2f%%  %s\n", s[f], f}' | sort -rn | head -"$N"
