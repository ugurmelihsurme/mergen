# PLAN — CCSDS MO over DDS (mo_dds_app)

> **Requirements:** [REQUIREMENTS.md](REQUIREMENTS.md) · **Tracking:** [BACKLOG.md](BACKLOG.md) · **Design:** [ARCHITECTURE.md](ARCHITECTURE.md) · **Deploy:** [DEPLOY.md](DEPLOY.md) · **Vendor:** [VENDOR.md](VENDOR.md)

**Goal:** Pluggable transport backends (ZMQ → Cyclone DDS → Fast DDS) on top of CCSDS Mission Operations (CNES libccsdsmo, vendored), size/type-based automatic routing + JSON reporting, and a facade/REST API exposing all of it; everything builds in a closed network with only a compiler (all 3P sources vendored).

**Architecture:** A `dds_backend_ops` vtable layer on top of the CNES `mal_binding` interface; `maldds_core` carries message mapping + policy engine + metrics. Backends are selected with build options. The deploy package defaults to self-contained static linking.

**Tech Stack:** C11 (CNES core), CMake ≥3.17, ZeroMQ 4.3.5 (MPL-2.0), Eclipse Cyclone DDS (EPL-2.0), eProsima Fast DDS+fastcdr+foonathan_memory (Apache-2.0), later cpp-httplib (MIT) for the facade.

## Global Constraints
- The build requires no internet access; 3P sources live under `third_party/` ([VENDOR.md](VENDOR.md)).
- Default: static linking (`BUILD_SHARED_LIBS=OFF`), Release.
- `maltcp` is off in the Windows build (pthread); libsodium/TLS off.
- GCC/Clang/MSVC compatibility; C standard: C99+ (justified exceptions possible in modules). The C++ base is two-tier: the vendored CNES tree is C++11, our sources use `MO_CXX_STANDARD` (default **17**, 14 for old MSVC).
- A backlog item is not marked DONE without evidence (acceptance rule in [REQUIREMENTS.md](REQUIREMENTS.md)); progress numbers are re-counted from the items by `scripts/check_tracking.sh` and run in ctest as `tracking` — record rot breaks the test.

## Phases
| Phase | Output | Verification | Status | Backlog |
|---|---|---|---|---|
| 0 | mal chain builds in-tree; encoding roundtrip; compat shim; option skeleton | `testencoding` exit 0; MinGW smoke | 🔨 5/7 (B-004 ⛔, B-006 open) | [B-000..006](BACKLOG.md#b-000) |
| 1 | libzmq vendor, malzmq, `backend_ops.h` vtable, pubsub+invoke demos, unit test infra, continue-without-asking + stall check | two-process live demo | ✅ 7/7 | [B-010..016](BACKLOG.md#b-010) |
| 2a | cyclonedds vendor, Cyclone backend smoke, maldds_core mapping, demos on Cyclone | smoke ctest + same demo over DDS | ✅ 4/4 (B-020/B-021/B-022/B-023) | [B-020..023](BACKLOG.md#b-020) |
| 2b | fastdds vendor + C wrapper backend | same demo over FastDDS | ✅ 2/2 (B-030, B-031) | [B-030..031](BACKLOG.md#b-030) |
| 2c | Policy engine + fallback + JSONL/JSON reporting + benchmark | large/small messages route automatically, JSONL evidence | ✅ 3/3 (B-041/B-042/B-043) | [B-041..043](BACKLOG.md#b-041) |
| 3 | Facade C API, REST JSON (NiFi compatible), deploy packages | clean-checkout offline build + package demo | 🔨 2/5 (B-051 ✅, B-061 ✅; B-052 ⏸ parked, B-062 leg ⛔ on B-004, B-063 next) | [B-051..063](BACKLOG.md#b-051) |

Extra: [Observability](BACKLOG.md#b-070) (B-070 logging, test infrastructure inside B-015) ✅ completed.

**Next task: B-063** (THIRD_PARTY_NOTICES.md + deploy package integration; REQ-LIC-01) — depends B-061 ✅ (2026-12-13: install/export surface + consumer gate in five trees + `package.sh`/`package.ps1` + zip; the package scripts already copy THIRD_PARTY_NOTICES.md in when present). Rationale: B-052 ⏸ parked pending network-download approval; B-062 cannot close until B-004 (Windows leg) → B-063 is the only fully unblocked completable item; priority-table rows 7/8 swapped 2026-12-13. Rationale and first step in the [BACKLOG.md](BACKLOG.md) "📍 WHERE WE ARE" section.

## Blockers and replanning
> When the one-hour rule fires (`scripts/stall_check.sh` rc=2), **one line** is written here:
> date · duration · root cause · decision. Procedure: [AGENTS.md](AGENTS.md) §"Replanning".
> An empty section = the clock never fired (or fired and the record is missing — `tracking` makes that red).

| Date | Duration | Root cause | Decision |
|---|---|---|---|
| 2026-11-22 | 2s51d (since B-020) | 3 commits were produced in the last hours (continue-without-asking mechanism + test_hygiene guard) but **no `[x]`** — the work was unplanned, the clock did not see it | The work was added retroactively as an item and closed with evidence ([B-016](BACKLOG.md#b-016)); the rule "[x] without a commit = planning defect" went into AGENTS.md; **returned to B-021** (its dependency B-020 ✅, guards green — no other blocker) |
| 2026-11-30 | 8g (699051 s, since B-016) | The old B-021 was too large for the one-hour rule: core mapping + backend + 2 demos as a single item (L), and on top of that the demos only accepted `--backend zmq`, so no visible progress could be produced before the whole item finished; work stopped after the mechanism was set up | B-021 was split into three items: **B-021** smoke (does the vendored library actually move data — the biggest unknown, S) → **B-022** `maldds_core` mapping + unit tests (transport-independent, M) → **B-023** demos with `--backend cyclone` (M); REQ-FUNC-03 completion is now tied to B-023 |
| 2026-12-08 | 47s57dk (since B-023) | B-042 was started in the previous session but left half-done and uncommitted: the router core (`mo_router.c`) + emit layer (`mo_router_emit.c`) + 9 unit guards were written and green (55 cases / 654 assertions; `verify --quick` GREEN), but the wiring to the send path (no `note_tx/note_rx` callers), the live evidence script and the records were not done — the session ended mid-item, 0 commits since B-023 | No external blocker; the order does not change (the pointer stays on B-042). The blocker is removed in two steps: (1) the verified green slice is committed as incremental commits (no behavior change since the hooks were not called yet), (2) `note_tx/note_rx` are wired to the real send path + `scripts/check_routing.sh` live evidence (example: `check_logging.sh`) + docs/records — B-042 is closed with evidence |
| 2026-12-06 | 15s16dk (since B-021) | B-022's "chunk with malsplitbinary" wording has no counterpart in the vendor API: `malsplitbinary` is a bitfield MAL encoding format (packs booleans into bytes), NOT a message-splitting mechanism; also `mo_dds_core.c` only built with `MO_TRANSPORT_DDS_CYCLONE=ON`, contradicting the unit-test policy (builds in every configuration) — the item could not start | B-022 was split into substeps with the OpenCode analysis (0a CMake conditionality → 1 guard tests → 2 chunk layer → 3 backend e2e → 4 records); chunking will be designed as **outer framing** in our own layer, the v1 envelope preserved byte-for-byte; the threshold constant will be defined as a named constant in `mo_dds_core.h` (moves to config in B-042); the "v2, see B-022" comment inconsistency in the header will be fixed in step 4 |
| 2026-12-10 | 48s (since B-042) | The session stopped after the B-042 closing (550d02b); the user gave an unplanned new directive: **all documentation must stay in English** (readme/architecture/vendor/changelog/…). No external blocker; root cause: unplanned work — the clock fired exactly on this | The work was added to the backlog as **B-071** (REQ-DOC-02), the pointer moved B-051→B-071; B-051 keeps its place (2nd row in the priority table). Critical constraint: the guard scripts parse Turkish tokens (`SIRADAKİ İŞ`, `kanıt:`, `sonraki:`, …) — translation and token migration must be in the SAME commit, otherwise the `tracking` guard goes red |
| 2026-12-12 | 39h44m (since B-051, 30f8cfe) | The session ended right after the B-051 close-out commit; the clock fired during the gap. On resumption two record defects surfaced: (1) the hand-written NEXT TASK rationale described a "dual-transport fan-out" that is **not** B-043 (the real item: size-based benchmark / threshold calibration, REQ-FUNC-06) — `check_tracking.sh` audits IDs, not prose, so the wrong description passed the guard; (2) B-043's dependency **B-030 is open** and gated on network-download approval (AGENTS.md "do not do without asking"), so the pointer names a task that cannot start | Records corrected (WHERE WE ARE rationale + priority-table dependency + this line). No code written while STALL. The pointer decision needs one user question: approve the B-030 download (pointer → B-030) or reorder to the unblocked **B-061** (packaging, depends B-051 ✅, no network) |
| 2026-12-12 | 6h09m (since B-030 close, 1c9f5c7) | B-031 (M) is a single un-sliced item — C++ API reconnaissance + wrapper + test + registry + CMake + records — and the session produced 0 commits: reconnaissance of the vendored Fast DDS 3.6.3 C++ API consumed the hour without a committable artifact | No external blocker (B-030 ✅, all pieces present). B-031 is executed as committable slices: (1) red test `tests/test_backend_fastdds.cpp` + registry/test wiring, (2) green `maldds/backend_fastdds.cpp` + build wiring, (3) build-tree evidence + records/advance. Pointer stays on B-031 |

## Decisions (locked)
1. Cyclone-first ordering (C API, fits the pure-C core); FastDDS as the second backend for large messages.
2. Policy default: ≤8KB→cyclone, >8KB→fastdds; type/override rules in config. ([ARCHITECTURE.md](ARCHITECTURE.md#policy-engine-phase-2c))
3. Reporting: JSONL stream + windowed stats JSON; REST later serves the same schema.
4. Deployment: `deploy/<platform>/` self-contained; consumers use `find_package(moMalDDS)` or drop-in.
5. CNES code is changed as little as possible; structural changes are justified and noted in the commit.
6. DDS topic descriptor: codegen is **not run** in the build pipeline; `maldds/gen/mo_payload.[ch]` is generated **once** with vendored idlc 0.10.5 and committed as first-party source — the 0.10.5 C API requires an IDL-generated `dds_topic_descriptor_t` for `dds_create_topic`, a hand-written descriptor is not possible. B-020's "hand-declared opaque `octet sequence`" decision was refined this way; the Java dependency and the second serialization layer are still absent. Regeneration command + determinism: [maldds/gen/README.md](maldds/gen/README.md). (Implemented 2026-11-30, recorded 2026-12-05.)
