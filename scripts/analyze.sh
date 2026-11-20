#!/bin/sh
# Run Ghidra's automatic analysis on the 3393 exe and export raw map data to work/ghidra/out.
# Slow (minutes). The Ghidra project stays in work/ghidra for later scripted queries.
# Run inside `nix develop`.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
P="$ROOT/work/ghidra"; mkdir -p "$P/out"
if [ -d "$P/mm2.rep" ]; then mode="-process midtown2.exe -noanalysis"; else mode="-import $ROOT/work/game/midtown2.exe"; fi
# shellcheck disable=SC2086
ghidra-analyzeHeadless "$P" mm2 $mode \
  -scriptPath "$ROOT/tools/ghidra" -postScript ExportMap.java "$P/out" \
  -analysisTimeoutPerFile 3600
wc -l "$P"/out/*.tsv
