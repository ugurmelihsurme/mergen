#!/usr/bin/env bash
# advance_next.sh — move the "next step" pointer WITHOUT creating drift.
#
# "NEXT TASK" lives in BACKLOG.md and is repeated in PLAN.md. Edited by hand,
# those two disagree within a few commits (that is exactly the rot
# check_tracking.sh was written for). This script moves both together, refuses
# to point at a finished/nonexistent item, re-runs the guards, and rolls back
# if the result is red.
#
# Usage: advance_next.sh <B-XXX> ["short reason"]
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BL="$ROOT/BACKLOG.md"
PL="$ROOT/PLAN.md"
id="${1:-}"
reason="${2:-}"

if ! printf '%s' "$id" | grep -qE '^B-[0-9]{3}$'; then
    echo "usage: advance_next.sh <B-XXX> [\"reason\"]   (e.g. advance_next.sh B-042 \"policy record done\")" >&2
    exit 2
fi

if grep -qE '\[x\] \*\*'"$id"'\*\*' "$BL"; then
    echo "RED: $id is already completed ([x]) — the pointer does not move to finished work." >&2
    exit 1
fi
if ! grep -qE '\[ \] \*\*'"$id"'\*\*' "$BL"; then
    echo "RED: $id does not exist as an open item in BACKLOG.md." >&2
    exit 1
fi

old=$(grep -m1 'NEXT TASK' "$BL" | grep -oE 'B-[0-9]+' | head -1)
if [ "$old" = "$id" ]; then
    echo "NOT: the next task is already $id — nothing to move."
    exit 0
fi

bak_bl=$(mktemp); bak_pl=$(mktemp)
cp "$BL" "$bak_bl"; cp "$PL" "$bak_pl"
rollback() { cp "$bak_bl" "$BL"; cp "$bak_pl" "$PL"; echo "ROLLBACK done (guard red)."; }

# Only the FIRST id on each line is the pointer; the surrounding prose may
# legitimately mention other items (acceptance criteria etc.) — hence sub(), not gsub().
awk -v id="$id" 'BEGIN{p=0} !p && /NEXT TASK/ {sub(/B-[0-9]+/, id); p=1} {print}' "$bak_bl" > "$BL"
awk -v id="$id" 'BEGIN{p=0} !p && /\*\*Next task: B-/ {sub(/B-[0-9]+/, id); p=1} {print}' "$bak_pl" > "$PL"

if ! bash "$ROOT/scripts/check_tracking.sh" > /tmp/advance_guard.$$.log 2>&1; then
    sed 's/^/    /' /tmp/advance_guard.$$.log
    rm -f /tmp/advance_guard.$$.log
    rollback
    exit 1
fi
rm -f /tmp/advance_guard.$$.log "$bak_bl" "$bak_pl"

echo "OK: next task $old → $id${reason:+ ($reason)}"
cat <<EOF

The TWO remaining manual steps (the script does not invent prose — inventing would be worse):
  1) BACKLOG.md "📍 WHERE WE ARE": update the NEXT TASK paragraph's RATIONALE + FIRST STEP
     text and the priority-table row order for $id.
  2) When closing the item: [x] + 'evidence:' (command + output), CHANGELOG, related doc.

Verify: bash scripts/check_tracking.sh | tail -1
EOF