#!/bin/sh
# The version of this build: the number in VERSION when HEAD is its tag (v<number>) and
# nothing is changed, otherwise the number with the commit (0.9-1a2b3c4, -dirty with
# uncommitted changes). MM2FIX_VERSION, when set, wins (the release workflow sets it after
# checking the tag against VERSION). Used by build.sh (the DLL's log line) and package.sh.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
if [ -n "${MM2FIX_VERSION:-}" ]; then echo "$MM2FIX_VERSION"; exit 0; fi
V=$(tr -d ' \r\n' < "$ROOT/VERSION")
case "$V" in ''|*[!0-9.]*) echo "version.sh: VERSION holds no version number: '$V'" >&2; exit 1 ;; esac
git -C "$ROOT" rev-parse --git-dir >/dev/null 2>&1 || { echo "$V"; exit 0; }
DIRTY=$(git -C "$ROOT" status --porcelain --untracked-files=no | grep -q . && echo -dirty || true)
if [ "$(git -C "$ROOT" tag --points-at HEAD | grep -x "v$V" || true)" = "v$V" ] && [ -z "$DIRTY" ]; then
  echo "$V"
else
  echo "$V-$(git -C "$ROOT" rev-parse --short=7 HEAD)$DIRTY"
fi
