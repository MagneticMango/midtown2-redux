#!/bin/sh
# Decompile functions of the game exe with Ghidra (needs scripts/analyze.sh to have run).
#   scripts/decomp.sh <addr> [addr...]     -> work/ghidra/decomp/<first addr>.c, also printed
# The output is derived from the game's code: it stays under work/ and is never committed.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
P="$ROOT/work/ghidra"; mkdir -p "$P/decomp"
out="$P/decomp/$1.c"
ghidra-analyzeHeadless "$P" mm2 -process midtown2.exe -noanalysis -readOnly \
  -scriptPath "$ROOT/tools/ghidra" -postScript Decompile.java "$out" "$@" >/dev/null 2>&1
cat "$out"
