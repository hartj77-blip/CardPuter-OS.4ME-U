#!/usr/bin/env bash
# The top of a release's notes on GitHub: that version's "What's new" lines
# (image/stage-zeroos/files/whats-new, the same the device shows after the
# update), then .github/release-notes.md. The Release workflow adds GitHub's
# list of merged PRs under it.
#
# Usage: tools/release-notes.sh 0.9.12      (or v0.9.12, or 0.9.12-rc1)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
v=${1#v}
v=${v%%-*}   # a pre-release (0.9.12-rc1) gets the notes of 0.9.12

lines=$(awk -v v="$v" '
    /^[[:space:]]*#/ { next }
    /^[0-9][0-9.]*[[:space:]]*$/ { gsub(/[[:space:]]/, ""); on = ($0 == v); next }
    on && NF { sub(/^[[:space:]]*-[[:space:]]*/, ""); print "- " $0 }
' "$ROOT/image/stage-zeroos/files/whats-new")

if [ -n "$lines" ]; then
    printf '## What'"'"'s new in %s\n\n%s\n\n' "$v" "$lines"
else
    printf '## What'"'"'s new in %s\n\nFixes only; nothing you will notice.\n\n' "$v"
fi
if [ -s "$ROOT/.github/release-notes.md" ]; then
    cat "$ROOT/.github/release-notes.md"
    printf '\n'
fi
