# AGENTS.md — work-without-asking protocol in this repo

> Single source of truth: `NEXT TASK` in the [BACKLOG.md](BACKLOG.md) **📍 WHERE WE ARE** section.
> This file answers "which task, how, when to move on without asking". Instead of asking the user
> "what should I do?", run the loop defined here.

## Entry point (one command)
```bash
bash scripts/resume.sh
```
Output: git status · **next task (ID + acceptance criteria + dependency)** · ready build trees ·
evidence gate command. A new session starts with this; it does not need the previous conversation.

## Completion loop for one item
1. `bash scripts/resume.sh` → which task, which acceptance criteria, which first command.
2. **TDD:** write the guard/test first and see it **red**; then bring the code to green.
   (Evidence: in this repo B-041, B-020 and the records review were done this way.)
3. `bash scripts/verify.sh` → **evidence gate**. If it is red, the item is not DONE; bring it to green.
4. Update the records: BACKLOG item `[x]` + `evidence:` (command + output), the related REQ status,
   CHANGELOG entry, the necessary doc (VENDOR/DEPLOY/ARCHITECTURE).
5. `bash scripts/advance_next.sh <B-XXX> "<short reason>"` → moves the pointer **together**
   (BACKLOG `NEXT TASK` + PLAN `Next task`), refuses to point at a non-open item.
6. Commit: `type(scope): summary (B-XXX)` — one item = at least one commit; commits are not skipped
   even for work that produces no artifact (vendor/build).

The next item starts with the same loop. The loop repeats **without asking the user** as long as
`verify.sh` is green and the records are consistent.

## Replanning (one-hour rule)

Rule (the user's): **if no item was completed within one hour, stop writing code,
go back to the plan and surface what blocks progress.**

- The clock is **derived from git**, never hand-maintained: `scripts/stall_check.sh` finds the last
  commit in the BACKLOG.md history that increased the `[x]` count (which item, when) and measures
  the elapsed time. No separate state file → it cannot rot; a completion not in git did not happen.
- `resume.sh` shows this clock at the start of every session; `scripts/watchdog.sh`
  (or the `scripts/systemd/` units) poll on a timer even when nobody is watching.
- `stall_check.sh` **rc=2** (STALL) → **do not write code**, in order:
  1. read the report — blockers are judged against *the next task*; "waiting in queue" is
     information, not an action list;
  2. write one line into the `PLAN.md` **"Blockers and replanning"** section: date · duration ·
     root cause · decision;
  3. remove the blocker: split/reorder the item, add a missing item or break a dependency —
     if the order changed, `bash scripts/advance_next.sh <B-XXX> "replan: …"`;
  4. `bash scripts/verify.sh --quick` green → back to the loop.
- Root-cause rule: **a commit that produces no `[x]` is a planning defect.** If there are commits
  within an hour but no completion, that work was unplanned → do the item first, then re-sequence.
  (First case B-016, 2026-11-22 — the rule came out of the clock's first trigger.)
- This is NOT a ctest test (see the `stall_check.sh` header): elapsed time is not a build
  failure; rc=2 only says "switch from implementing to planning". `check_tracking.sh`
  audits the presence of the mechanism's parts (this section included), not the duration.

## DO NOT do without asking (stop, ask the user one clear question)
These are expensive to undo or depend on the outside world; "continue without asking" does not cover them:
- **root/sudo** installs (e.g. `mingw64-gcc-c++`, B-004)
- **network access**: downloading a new 3rd-party source, upgrading a vendor version
  (everything doable with the existing vendor tree is free)
- **destructive git**: history rewriting, force push, tag/branch deletion
- **scope change**: big work not in the backlog, license change,
  backwards-incompatible break of the public API (B-051)
- **the same error not solved in 3 attempts** → stop, report the evidence (command + output);
  no painting around it to fake green

## DO without asking (decisions are already locked — not asked again)
- Static linking default, C11 + `MO_CXX_STANDARD=17`, output `deploy/<platform>/`
- Vendor discipline: `third_party/` verbatim + `UPSTREAM.md` + no patches ([VENDOR.md](VENDOR.md))
- Locked versions: czmq **3.0.2**, Cyclone DDS **0.10.5**, spdlog 1.14.1, cJSON 1.7.18,
  Catch2 2.13.10 · **no idlc/Java codegen** (opaque `octet sequence`)
- Adding/extending tests, writing guards, syncing docs, fixing records, incremental commits

## Checkpoints (what to do when you see red)
| Red | Do |
|---|---|
| `scripts/verify.sh` | Bring it to green first; do not say DONE, do not advance the pointer |
| `scripts/check_tracking.sh` | Fix the **records** (not the script): counts, `evidence:`, `next:`, pointer |
| `scripts/check_vendor_complete.sh` | `git add -f` the missing vendor file; fix the ignore pattern |
| `scripts/check_test_hygiene.sh` | Fix the test to compare content with `std::string(...)`/`strcmp` |
| The "do not do without asking" list above | Ask one clear question, wait for the answer |

## Why so
- **Single source of truth:** if "next task" is written in two documents it inevitably contradicts;
  `advance_next.sh` moves both together, `check_tracking.sh` makes the contradiction red.
- **Evidence gate:** "DONE" is not an opinion, it is a reproducible command output.
- **A stale tree is fake evidence:** in a build tree without test registration `ctest` says "0 tests";
  `verify.sh --quick` writes that as **STALE** and does not count it as evidence. Likewise
  `check_test_hygiene.sh` exists because it was measured once: `const char *` == literal compares
  **addresses** — it passes by accident in a static build and breaks in a shared one (B-015).
- **Explicit boundaries:** unlimited autonomy means silent scope creep; the list above
  writes *where autonomy ends*. Asking inside the boundary is a loss of speed.