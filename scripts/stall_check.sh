#!/usr/bin/env bash
# stall_check.sh — the hourly "are we actually moving?" check.
#
# Rule it enforces (user's): if no backlog item has been COMPLETED within the
# last hour, stop implementing, surface what is blocking progress, and re-plan.
#
# The clock is DERIVED, not declared. There is no "progress.json" to forget to
# update: the last completion is found by walking the git history of BACKLOG.md
# for the commit that increased the number of `[x] **B-xxx**` items. If a
# completion is not in git, it did not happen — which is the property we want.
#
# This is NOT a ctest test. Elapsed time is not a build failure; making "an hour
# passed" red would train everyone to ignore red. It is a scheduling device:
# exit 2 means "switch from implementing to planning", nothing more.
#
# Usage:
#   stall_check.sh [--limit SECONDS] [--porcelain] [--note "what was tried"]
#     --limit N     staleness threshold, default 3600 (or $MO_STALL_LIMIT_S)
#     --porcelain   KEY=VALUE output for tooling instead of the report
#     --note "..."  record an attempt (no completion yet) in .mo/attempts.log
#
# Exit: 0 = progress is fresh, 2 = stale -> replan procedure (AGENTS.md),
#       1 = could not measure (no git history to read the clock from).
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
limit="${MO_STALL_LIMIT_S:-3600}"
porcelain=0
note=""

while [ $# -gt 0 ]; do
    case "$1" in
        --limit)     limit="${2:?--limit needs seconds}"; shift 2 ;;
        --porcelain) porcelain=1; shift ;;
        --note)      note="${2:?--note needs text}"; shift 2 ;;
        -h|--help)   sed -n '2,26p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) echo "unknown argument: $1" >&2; exit 1 ;;
    esac
done

if ! printf '%s' "$limit" | grep -qE '^[0-9]+$'; then
    echo "limit must be seconds (a number), given: $limit" >&2; exit 1
fi

# ---------------------------------------------------------------- attempt log
# An hour of work with no commit produces no evidence at all. Notes make that
# visible ("effort without output" is itself a replan trigger). Local-only file.
if [ -n "$note" ]; then
    mkdir -p "$ROOT/.mo"
    printf '%s\t%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)" "$note" >> "$ROOT/.mo/attempts.log"
fi

git -C "$ROOT" rev-parse --git-dir >/dev/null 2>&1 || {
    echo "STALL: UNMEASURABLE — not a git repository, the completion clock cannot be derived." >&2
    exit 1
}

python3 - "$ROOT" "$limit" "$porcelain" <<'PY'
import os, re, subprocess, sys, time

root, limit, porcelain = sys.argv[1], int(sys.argv[2]), sys.argv[3] == "1"

def git(*args):
    r = subprocess.run(("git", "-C", root) + args, capture_output=True, text=True)
    return None if r.returncode != 0 else r.stdout

DONE = re.compile(r'^- (?:<a id="b-\d+"></a>)?- \[x\] \*\*(B-\d+)\*\*', re.M)
OPEN = re.compile(r'^- (?:<a id="b-\d+"></a>)?- \[ \] \*\*(B-\d+)\*\*(.*)$', re.M)
DEP  = re.compile(r'(?<![`])depends:\s*([^*]*)')  # backtick-guard: token-map literals in docs do not count
BID  = re.compile(r'B-\d{3}')

# ------------------------------------------------------------------ the clock
# Newest first: the first commit that INCREASED the completed count is the last
# completion. Walking it also reveals regressions (an item flipped back).
log = git("log", "--format=%H %ct", "--", "BACKLOG.md")
if log is None or not log.strip():
    print("STALL: UNMEASURABLE — no git history for BACKLOG.md.")
    sys.exit(1)

entries = []
for line in log.strip().splitlines():
    sha, ct = line.split()
    txt = git("show", f"{sha}:BACKLOG.md")
    if txt is not None:
        entries.append((sha, int(ct), set(DONE.findall(txt))))

last = None            # (sha, ts, newly done ids)
regressions = []
prev_newer = None
prev_meta = None       # (sha, ts) of the NEWER commit in the current pair
for sha, ts, ids in entries:                      # newest -> oldest
    if prev_newer is None:
        prev_newer = ids
        prev_meta = (sha, ts)
        continue
    added, removed = prev_newer - ids, ids - prev_newer
    if added:
        # The delta belongs to the NEWER commit, not this one: `added` = done
        # in prev_meta but not in `ids`. Charging it to `sha` blamed the parent
        # (off-by-one) — B-021's own completion commit was charged to the
        # replan commit 5 days earlier, fabricating a false stall.
        last = (prev_meta[0], prev_meta[1], sorted(added))
        break
    if removed:
        regressions.append((sha, ts, sorted(removed)))
    prev_newer = ids
    prev_meta = (sha, ts)

now = int(time.time())
if last is None:
    # Nothing has ever been completed: measure from the first BACKLOG commit.
    first_sha, first_ts = entries[-1][0], entries[-1][1]
    age = now - first_ts
    last_sha, last_ids = first_sha, []
    basis = f"no item ever completed; first BACKLOG commit {first_sha[:7]}"
else:
    last_sha, last_ts, last_ids = last
    age = now - last_ts
    basis = f"commit that marked {', '.join(last_ids)} [x]"# --------------------------------------------------- effort since last done
since_commits = []
if last is not None:
    out = git("log", "--format=%h %ad %s", "--date=short", f"{last_sha}..HEAD") or ""
    since_commits = [l for l in out.splitlines() if l.strip()]

# --------------------------------------------------------- the item in focus
bl = open(os.path.join(root, "BACKLOG.md"), encoding="utf-8").read()
m = re.search(r'NEXT TASK[^\n]*', bl)
# Terminal state (2026-12-13, backlog empty): the pointer deliberately names
# no item — guard the id search and remember the marker.
next_id = None
complete = False
if m:
    _bid = BID.search(m.group(0))
    next_id = _bid.group(0) if _bid else None
    complete = "BACKLOG COMPLETE" in m.group(0)

def item_line(bid):
    mm = re.search(r'^- (?:<a id="b-\d+"></a>)?- \[[ x]\] \*\*' + bid + r'\*\*(.*)$',
                   bl, re.M)
    return mm.group(0) if mm else ""

next_line = item_line(next_id) if next_id else ""
dep_txt = DEP.search(next_line)
deps = BID.findall(dep_txt.group(1)) if dep_txt else []
dep_raw = dep_txt.group(1).strip() if dep_txt else ""
# "depends: none (...)" means no dependency at all — not an external blocker.
ext_dep = bool(dep_txt) and not deps and not dep_raw.lower().startswith("none")

open_items = {bid: rest for bid, rest in OPEN.findall(bl)}
# The one-hour rule has nothing to replan toward when the backlog is empty:
# that is the project's resting state, not a stall. (An inconsistent record —
# marker + open items — is NOT terminal; the checks below still flag it.)
terminal = complete and not open_items

# ------------------------------------------------------- blocker extraction
# "Prevents progress" is judged against the item in focus. An unmet dependency
# of some far-future item is queue information, not a blocker — mixing the two
# produces a list nobody acts on, which is how a report becomes noise.
blockers = []      # (kind, who, what) — these stop the NEXT item
queued = []        # (who, what) — unsequenced work, informational
if last is not None and age > limit and not terminal:
    blockers.append(("time", next_id or "?",
                     f"no item completed for {age // 3600}h {age % 3600 // 60}m "
                     f"(threshold {limit // 60}m)"))
for bid, rest in open_items.items():
    if "BLOCKED" in rest:
        blockers.append(("blocked", bid, "item carries the ⛔ BLOCKED marker"))
    d = DEP.search(rest)
    if not d:
        continue
    for dep in BID.findall(d.group(1)):
        if dep in open_items:
            if bid == next_id:
                blockers.append(("dependency", bid,
                                 f"the next task's dependency {dep} is still open"))
            else:
                queued.append((bid, f"{dep} open"))
if ext_dep:
    blockers.append(("external-dependency", next_id,
                     (dep_raw.rstrip('*').strip() or "external condition") +
                     " — the code side can do its part but cannot close it (AGENTS.md: root/sudo is on the user)"))
if terminal:
    pass  # the pointer deliberately names no item — not a record error
elif not next_line:
    blockers.append(("record", "NEXT TASK",
                     "the pointer does not resolve to an item — run check_tracking.sh"))
elif not re.search(r'next:', next_line):
    blockers.append(("record", next_id, "the item has no 'next:' — first step undefined"))
if regressions:
    r = regressions[0]
    blockers.append(("regression", ", ".join(r[2]),
                     f"an item completed in commit {r[0][:7]} is open again — "
                     f"its evidence may be invalid"))

# ------------------------------------------------------ cheap guard signals
guard_fail = []
for s in ("check_tracking.sh", "check_vendor_complete.sh", "check_test_hygiene.sh"):
    p = os.path.join(root, "scripts", s)
    if os.path.exists(p):
        r = subprocess.run(("bash", p, root), capture_output=True, text=True)
        if r.returncode != 0:
            tail = [l for l in (r.stdout + r.stderr).splitlines() if l.strip()]
            guard_fail.append((s, tail[-1] if tail else f"rc={r.returncode}"))

attempts = []
alog = os.path.join(root, ".mo", "attempts.log")
if os.path.exists(alog):
    attempts = open(alog, encoding="utf-8").read().strip().splitlines()[-5:]

stale = age > limit and not terminal
fmt_age = f"{age // 3600}h {age % 3600 // 60}m"

if porcelain:
    print(f"STALE={'1' if stale else '0'}")
    print(f"AGE_S={age}")
    print(f"LIMIT_S={limit}")
    print(f"LAST_DONE={','.join(last_ids) if last_ids else 'NONE'}")
    print(f"LAST_SHA={last_sha[:7]}")
    print(f"NEXT_ID={next_id}")
    print(f"COMPLETE={1 if terminal else 0}")
    print(f"BLOCKERS={len(blockers)}")
    print(f"QUEUED={len(queued)}")
    print(f"GUARD_FAIL={len(guard_fail)}")
    sys.exit(2 if stale else 0)

print("=== STALL CHECK ===")
print(f"  Threshold       : {limit // 60} m")
print(f"  Last completion : {basis}"
      + (f"  [{', '.join(last_ids)}]" if last_ids else "")
      + f"\n                    commit {last_sha[:7]}, {fmt_age} ago")
print(f"  Since then      : {len(since_commits)} commit(s) "
      + ("(effort without output ← replan trigger)"
         if since_commits and stale else ""))
print(f"  Attempt notes   : {len(attempts)} record(s)"
      + (f" (last: {attempts[-1].split(chr(9))[-1][:70]})" if attempts else ""))

if since_commits:
    print("\n  Recent commits:")
    for c in since_commits[:6]:
        print(f"    {c[:100]}")

if blockers or guard_fail:
    print("\n=== BLOCKING PROGRESS ===")
    for kind, who, what in blockers:
        print(f"  [{kind}] {who}: {what}")
    for s, msg in guard_fail:
        print(f"  [guard-red] {s}: {msg}")
else:
    print("\n=== NOTHING BLOCKS PROGRESS === "
          "(the next task's dependency is not open, guards are green)")

if queued:
    print(f"\n=== WAITING IN QUEUE ({len(queued)}) — not blockers, dependency chain ===")
    for bid, what in queued:
        print(f"  {bid} ← {what}")

if terminal:
    print(f"\nSTALL: NO — backlog complete (no open items); the one-hour rule "
          f"has nothing to replan. New work enters as a new BACKLOG item; "
          f"the loop resumes with it.")
else:
    print(f"\n{'STALL: YES' if stale else 'STALL: NO'} "
          + (f"— no item completed for {fmt_age}; GO BACK TO PLANNING (AGENTS.md §Replanning), "
             f"do not keep writing code." if stale
             else f"— last completion {fmt_age} ago, within the threshold; continue the item."))
sys.exit(2 if stale else 0)
PY