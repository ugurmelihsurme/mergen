#!/usr/bin/env bash
# resume.sh — start here. Prints where we are and what to do next, so a fresh
# session (or a CI job) can pick up work without re-reading the chat history or
# asking the user. Single source of truth: BACKLOG.md "NEXT TASK".
#
# Usage: resume.sh [--porcelain]   (--porcelain = KEY=VALUE lines for tooling)
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BL="$ROOT/BACKLOG.md"
porcelain=0
[ "${1:-}" = "--porcelain" ] && porcelain=1

[ -f "$BL" ] || { echo "resume: no BACKLOG.md in $ROOT" >&2; exit 1; }

next_line=$(grep -m1 'NEXT TASK' "$BL" || true)
next_id=$(printf '%s' "$next_line" | grep -oE 'B-[0-9]+' | head -1)
progress=$(grep -m1 -E '^## Progress: [0-9]+/[0-9]+' "$BL" | sed -E 's/^## Progress: //')
item=$(grep -m1 -E '\[[ x]\] \*\*'"$next_id"'\*\*' "$BL" || true)

# Terminal state: the backlog is empty — the pointer names no item and the
# "item not found" fallback would misreport a record error that is not there.
if printf '%s' "$next_line" | grep -q 'BACKLOG COMPLETE'; then
    next_label="none — BACKLOG COMPLETE"
    [ -n "$item" ] && item=""
    item_line="  backlog empty — every item is closed; new work enters as a new BACKLOG item"
else
    next_label="${next_id:-UNDEFINED}"
    item_line="${item:-  item not found in BACKLOG.md — record error, see scripts/check_tracking.sh}"
fi

# ------------------------------------------------------------- build trees
# A tree configured before a test was registered still builds and passes, but it
# silently tests less than the current tree — mark it instead of printing "0".
tree_report=""
declare -a tree_lines=()
for d in "$ROOT"/build*/; do
    [ -f "$d/CMakeCache.txt" ] || continue
    name=$(basename "$d")
    feats=""
    grep -q 'MO_TRANSPORT_ZMQ:BOOL=ON' "$d/CMakeCache.txt" 2>/dev/null && feats="$feats zmq"
    grep -q 'MO_TRANSPORT_DDS_CYCLONE:BOOL=ON' "$d/CMakeCache.txt" 2>/dev/null && feats="$feats cyclone"
    grep -q 'BUILD_SHARED_LIBS:BOOL=ON' "$d/CMakeCache.txt" 2>/dev/null && feats="$feats shared"
    ntests=$(cd "$d" && ctest -N 2>/dev/null | grep -c 'Test *#' || true)
    tree_lines+=("$name|${feats:-plain}|${ntests:-0}|$d")
done

if [ "${#tree_lines[@]}" -eq 0 ]; then
    tree_report="    (none) — first configure: cmake --preset linux-x64"$'\n'
else
    max=0
    for line in "${tree_lines[@]}"; do
        n=$(printf '%s' "$line" | cut -d'|' -f3)
        [ "$n" -gt "$max" ] && max=$n
    done
    for line in "${tree_lines[@]}"; do
        name=$(printf '%s' "$line" | cut -d'|' -f1)
        feats=$(printf '%s' "$line" | cut -d'|' -f2)
        n=$(printf '%s' "$line" | cut -d'|' -f3)
        dir=$(printf '%s' "$line" | cut -d'|' -f4)
        stale=""
        [ "$n" -lt "$max" ] && stale="  ← STALE (reconfigure: cmake -S . -B $name <same flags>)"
        tree_report="$tree_report    $name [$feats] tests=$n$stale"$'\n'
    done
fi

dirty=$(git -C "$ROOT" status --porcelain 2>/dev/null | wc -l)
head_commit=$(git -C "$ROOT" log --oneline -1 2>/dev/null || echo '(no git)')

# ------------------------------------------------------------- stall clock
# The one-hour rule (AGENTS.md) must be visible where the work starts, not in a
# wiki nobody opens. Derived from git by stall_check.sh --porcelain; never a
# second hand-maintained counter.
stall_line="    (not measured — git history unreadable)"
stall_stale=0
if [ -x "$ROOT/scripts/stall_check.sh" ]; then
    pout=$(bash "$ROOT/scripts/stall_check.sh" --porcelain 2>/dev/null)
    prc=$?
    age=$(printf '%s\n' "$pout" | sed -n 's/^AGE_S=//p')
    last=$(printf '%s\n' "$pout" | sed -n 's/^LAST_DONE=//p')
    blk=$(printf '%s\n' "$pout" | sed -n 's/^BLOCKERS=//p')
    [ "${prc:-0}" -eq 2 ] && stall_stale=1
    if [ -n "${age:-}" ]; then
        stall_line="    last completion: ${last:-?} · ${age}s ago · blockers: ${blk:-0}"
        if [ "$stall_stale" -eq 1 ]; then
            stall_line="$stall_line"$'\n'"    ⛔ STALL: threshold exceeded → bash scripts/stall_check.sh, then AGENTS.md §Replanning"
        fi
    fi
fi

if [ "$porcelain" -eq 1 ]; then
    printf 'NEXT_ID=%s\n' "${next_id:-NONE}"
    printf 'PROGRESS=%s\n' "$progress"
    printf 'DIRTY=%s\n' "$dirty"
    printf 'HEAD=%s\n' "$head_commit"
    printf 'ITEM=%s\n' "$item"
    printf 'STALL_STALE=%s\n' "$stall_stale"
    exit 0
fi

cat <<EOF
=== STATUS ===
HEAD     : $head_commit
Changes  : $dirty file(s) $([ "$dirty" -eq 0 ] && echo '(clean)' || echo '← settle these first')
Progress : $progress
Progress clock:
$stall_line

=== NEXT TASK: $next_label ===
$item_line

=== BUILD TREES ===
$tree_report
=== HOW TO PROCEED (AGENTS.md loop) ===
  0) ⏱ Progress clock above: if STALL, do not write code → bash scripts/stall_check.sh
     and AGENTS.md §Replanning (one-hour rule)
  1) apply the item's 'next:' field above (TDD: drive the test red first)
  2) bash scripts/verify.sh          ← evidence gate (no DONE while red)
  3) BACKLOG: close the item with [x] + 'evidence:'; CHANGELOG + related doc
  4) bash scripts/advance_next.sh <B-XXX> "reason"   ← moves the pointer together
  5) git commit  → again: bash scripts/resume.sh

Not done without asking (root/sudo, network downloads, destructive git, scope change): AGENTS.md
EOF