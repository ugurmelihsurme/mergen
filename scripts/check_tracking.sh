#!/usr/bin/env bash
# check_tracking.sh — makes the plan/backlog bookkeeping machine-checkable.
#
# Why this exists: progress used to be a hand-written number in BACKLOG.md.
# A wrong count is invisible until someone re-counts by hand, which means it is
# never re-counted. This script re-counts everything from the item lines and
# fails on any disagreement (ctest runs it, see tests/CMakeLists.txt).
#
# Checks:
#   1. header "N/M -> **P%**" matches the items that actually exist
#   2. every section header "[done/total]" matches its items
#   3. every "[x]" item carries an "evidence:" (acceptance rule: no evidence, no DONE)
#   4. every "[ ]" item carries a "next:" (no item without a next step)
#   5. every item has a stable "<a id="b-NNN">" anchor (other docs link to it)
#   6. "NEXT TASK" names an item that is still open — or declares the terminal
#      state "BACKLOG COMPLETE" (backlog empty; strict: any open item or a
#      count disagreement still fails the run)
#   7. REQUIREMENTS rows agree with BACKLOG: ✅ <=> all linked items are [x]
#
# Exit: 0 = consistent, 1 = inconsistent. Usage: check_tracking.sh [root]
set -uo pipefail

ROOT="${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
BACKLOG="$ROOT/BACKLOG.md"
REQS="$ROOT/REQUIREMENTS.md"

for f in "$BACKLOG" "$REQS"; do
    [ -f "$f" ] || { echo "FAIL: missing $f" >&2; exit 1; }
done

fail=0
bad() { printf 'FAIL: %s\n' "$*"; fail=1; }
ok()  { printf 'ok:   %s\n' "$*"; }

# ---------------------------------------------------------------- item counting
# Anchors are not part of the match: items look like
#   - <a id="b-006"></a>- [ ] **B-006** ...
# so counting on the checkbox + ID alone survives any formatting choice.
done_ids=$(grep -oE '\[x\] \*\*B-[0-9]+\*\*' "$BACKLOG" | grep -oE 'B-[0-9]+' | sort -u)
todo_ids=$(grep -oE '\[ \] \*\*B-[0-9]+\*\*' "$BACKLOG" | grep -oE 'B-[0-9]+' | sort -u)
n_done=$(printf '%s\n' "$done_ids" | grep -c . || true)
n_todo=$(printf '%s\n' "$todo_ids" | grep -c . || true)
n_total=$((n_done + n_todo))

if [ "$n_total" -eq 0 ]; then
    bad "no items matched in BACKLOG.md — the item format changed; fix this script"
    exit 1
fi

# ------------------------------------------------------- header: N/M -> **P%**
header=$(grep -m1 -E '^## Progress: [0-9]+/[0-9]+' "$BACKLOG" || true)
if [ -z "$header" ]; then
    bad "no '## Progress: N/M' header line in BACKLOG.md"
else
    h_done=$(printf '%s' "$header" | sed -E 's|^## Progress: ([0-9]+)/.*|\1|')
    h_total=$(printf '%s' "$header" | sed -E 's|^## Progress: [0-9]+/([0-9]+).*|\1|')
    h_pct=$(printf '%s' "$header" | sed -nE 's|.*\*\*([0-9]+)%.*|\1|p')

    if [ "$h_done" != "$n_done" ] || [ "$h_total" != "$n_total" ]; then
        bad "header says $h_done/$h_total but items say $n_done/$n_total ($n_todo open)"
    else
        ok "header count $h_done/$h_total matches the items"
    fi

    real_pct=$(awk -v d="$n_done" -v t="$n_total" 'BEGIN { printf "%d", (100*d/t)+0.5 }')
    if [ -n "$h_pct" ] && [ "$h_pct" != "$real_pct" ]; then
        bad "header says ${h_pct}% but $n_done/$n_total is ${real_pct}%"
    else
        ok "header percent matches ($real_pct%)"
    fi
fi

# ------------------------------------------------ per-section "[done/total]"
section_report=$(awk '
    function flush() {
        if (sec == "" || sp == "") return
        if (sd != sp || st != sq)
            printf "section \"%s\" header says [%d/%d] but items are [%d/%d]\n", sec, sp, sq, sd, st
    }
    /^## / {
        flush()
        sec = $0; sp = ""; sq = ""; sd = 0; st = 0
        if (match($0, /\[[0-9]+\/[0-9]+\]/)) {
            split(substr($0, RSTART + 1, RLENGTH - 2), p, "/")
            sp = p[1]; sq = p[2]
        }
        next
    }
    /\[x\] \*\*B-[0-9]+\*\*/ { sd++; st++ }
    /\[ \] \*\*B-[0-9]+\*\*/ { st++ }
    END { flush() }
' "$BACKLOG")
if [ -n "$section_report" ]; then
    while IFS= read -r line; do bad "$line"; done <<< "$section_report"
else
    ok "section headers match their items"
fi

# --------------------------------------------- per-item required annotations
missing_evidence=""
while IFS= read -r line; do
    id=$(printf '%s' "$line" | grep -oE '\*\*B-[0-9]+\*\*' | head -1 | tr -d '*')
    printf '%s' "$line" | grep -q 'evidence:' || missing_evidence="$missing_evidence $id"
done < <(grep -E '\[x\] \*\*B-[0-9]+\*\*' "$BACKLOG")
if [ -n "$missing_evidence" ]; then
    bad "marked [x] without 'evidence:' (evidence is the acceptance rule):$missing_evidence"
else
    ok "every [x] item carries evidence"
fi

missing_next=""
while IFS= read -r line; do
    id=$(printf '%s' "$line" | grep -oE '\*\*B-[0-9]+\*\*' | head -1 | tr -d '*')
    printf '%s' "$line" | grep -q 'next:' || missing_next="$missing_next $id"
done < <(grep -E '\[ \] \*\*B-[0-9]+\*\*' "$BACKLOG")
if [ -n "$missing_next" ]; then
    bad "open without 'next:' (every open item must say what happens next):$missing_next"
else
    ok "every open item carries a next step"
fi

# ----------------------------------------------------------------- anchors
missing_anchor=""
for id in $done_ids $todo_ids; do
    low=$(printf '%s' "$id" | tr '[:upper:]' '[:lower:]')
    grep -q "<a id=\"$low\">" "$BACKLOG" || missing_anchor="$missing_anchor $id"
done
if [ -n "$missing_anchor" ]; then
    bad "items without a <a id=\"b-...\"> anchor (links from other docs break):$missing_anchor"
else
    ok "every item has an anchor"
fi

# ------------------------------------------ "NEXT TASK" must name an open item
# Terminal state (added 2026-12-13 when the last item closed): the backlog is
# empty and the pointer names no item. The marker is strict, not an escape
# hatch — a false claim still fails: the header/section counts above must
# already agree with the items, and ANY open item trips this branch.
next_line=$(grep -m1 'NEXT TASK' "$BACKLOG" || true)
if [ -z "$next_line" ]; then
    bad "BACKLOG has no 'NEXT TASK' line — state the next step once, at the top"
elif printf '%s' "$next_line" | grep -q 'BACKLOG COMPLETE'; then
    if [ -n "$todo_ids" ]; then
        bad "'NEXT TASK' declares BACKLOG COMPLETE but these items are still open:$todo_ids"
    else
        ok "BACKLOG COMPLETE declared — no open items ($n_done/$n_total)"
    fi
else
    next_id=$(printf '%s' "$next_line" | grep -oE 'B-[0-9]+' | head -1 || true)
    if [ -z "$next_id" ]; then
        bad "'NEXT TASK' does not name an item id"
    elif printf '%s\n' "$done_ids" | grep -qx "$next_id"; then
        bad "'NEXT TASK' points at $next_id, which is already [x]"
    elif ! printf '%s\n' "$todo_ids" | grep -qx "$next_id"; then
        bad "'NEXT TASK' points at $next_id, which does not exist"
    else
        ok "next step is $next_id (open)"
    fi
fi

# ------------------------------- PLAN.md "Next task" must agree with BACKLOG
if [ -n "$next_line" ] && printf '%s' "$next_line" | grep -q 'BACKLOG COMPLETE'; then
    plan_line=$(grep -m1 -E '\*\*Next task: none — BACKLOG COMPLETE' "$ROOT/PLAN.md" || true)
    if [ -z "$plan_line" ]; then
        bad "BACKLOG declares BACKLOG COMPLETE but PLAN.md 'Next task' does not agree — one source of truth (use scripts/advance_next.sh)"
    else
        ok "PLAN.md next step agrees (BACKLOG COMPLETE)"
    fi
elif [ -n "$next_line" ] && [ -n "${next_id:-}" ]; then
    plan_line=$(grep -m1 -E '\*\*Next task: B-[0-9]+' "$ROOT/PLAN.md" || true)
    if [ -z "$plan_line" ]; then
        bad "PLAN.md has no 'Next task' line — the next step is declared in two places; both must exist and agree"
    else
        plan_id=$(printf '%s' "$plan_line" | grep -oE 'B-[0-9]+' | head -1)
        if [ "$plan_id" != "$next_id" ]; then
            bad "BACKLOG says next is $next_id but PLAN.md says $plan_id — one source of truth (use scripts/advance_next.sh)"
        else
            ok "PLAN.md next step agrees ($plan_id)"
        fi
    fi
fi

# ------------------------------------------ no-ask continuation mechanism
# AGENTS.md documents how to pick up the next backlog item without asking the
# user; resume/advance_next/verify are its moving parts. If they rot, "continue
# autonomously" silently stops working — so their presence is checked here.
mech_missing=""
for f in AGENTS.md scripts/resume.sh scripts/advance_next.sh scripts/verify.sh; do
    [ -f "$ROOT/$f" ] || mech_missing="$mech_missing $f"
done
for s in resume advance_next verify stall_check watchdog; do
    [ -x "$ROOT/scripts/$s.sh" ] || mech_missing="$mech_missing scripts/$s.sh(+x)"
done
if [ -n "$mech_missing" ]; then
    bad "no-ask continuation mechanism incomplete, missing:$mech_missing"
else
    grep -q 'scripts/resume.sh' "$ROOT/AGENTS.md" \
        || bad "AGENTS.md must point at scripts/resume.sh (the entry point)"
    grep -q 'Replanning' "$ROOT/AGENTS.md" \
        || bad "AGENTS.md must document the replan procedure (one-hour rule)"
    grep -qE '^## Blockers' "$ROOT/PLAN.md" \
        || bad "PLAN.md must keep the 'Blockers and replanning' section (stall reports are written there)"
    [ "$fail" -eq 0 ] && ok "continuation mechanism present (AGENTS.md + resume/advance_next/verify/stall_check/watchdog)"
fi

# ------------------------------- REQUIREMENTS <-> BACKLOG status consistency
req_report=$(awk -v done_list="$done_ids" '
    BEGIN {
        n = split(done_list, arr, "\n")
        for (i = 1; i <= n; i++) if (arr[i] != "") done[arr[i]] = 1
    }
    /^\| REQ-/ {
        nf = split($0, f, "|")
        req = f[2]; gsub(/^[ \t]+|[ \t]+$/, "", req)
        status = f[nf - 1]; gsub(/^[ \t]+|[ \t]+$/, "", status)
        s = $0; nref = 0; all_done = 1
        while (match(s, /B-[0-9]+/)) {
            id = substr(s, RSTART, RLENGTH)
            s = substr(s, RSTART + RLENGTH)
            nref++
            if (!(id in done)) all_done = 0
        }
        if (nref == 0) next
        if (all_done && status !~ /✅/)
            printf "%s links only to [x] items but status is \"%s\" (should be ✅)\n", req, status
        if (!all_done && status ~ /✅/)
            printf "%s is marked ✅ but not all linked backlog items are [x]\n", req
    }
' "$REQS")
if [ -n "$req_report" ]; then
    while IFS= read -r line; do bad "$line"; done <<< "$req_report"
else
    ok "REQUIREMENTS status agrees with BACKLOG"
fi

# --------------------------------------------------------------------- verdict
if [ "$fail" -ne 0 ]; then
    echo "TRACKING: FAILED (the records disagree — fix the records, not this script)"
    exit 1
fi
echo "TRACKING: OK ($n_done/$n_total done, $n_todo open)"
exit 0
